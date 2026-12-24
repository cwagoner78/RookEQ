#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <type_traits>
#include <vector>

#include "Band.h"
#include "Biquad.h"
#include "Dynamics.h"
#include "FilterDesign.h"

namespace rookeq
{
template <int NumBands, int NumChannels>
class BandChain
{
public:
    static constexpr int numBands = NumBands;
    static constexpr int numChannels = NumChannels;
    static constexpr int sectionsPerBand = BandDesign::maxSections;
    static constexpr int updateInterval = 32;
    static constexpr double toggleFadeSeconds = 0.050;

    void prepare (double sampleRate, int maxBlockSize = 8192)
    {
        sr = sampleRate;
        structuralFadeLen = std::max (1, int (0.015 * sr));
        // Allow one cycle at 20 Hz for a switched cut to settle.
        toggleFadeLen = std::max (1, int (toggleFadeSeconds * sr));
        fadeLen = structuralFadeLen;
        scratch.assign (size_t (std::max (1, maxBlockSize)), 0.0f);
        prime();
    }

    void prime() noexcept
    {
        for (int b = 0; b < NumBands; ++b)
        {
            smoothed[b] = target[b];
            slot[0].designs[b].build (smoothed[b], sr);
            slot[1].designs[b] = slot[0].designs[b];
            designTarget[b] = slot[0].designs[b];
            dynamics[b].prepare (sr);
        }
        rebuildAll = true;
        offLive.fill (false);
        active = 0;
        pending = 0;
        fading = false;
        fadeRemaining = 0;
        blockFadeStart = 0;
        reset();
    }

    void reset() noexcept
    {
        for (auto& s : slot)
            for (auto& chan : s.state)
                for (auto& bq : chan)
                    bq.reset();
        for (auto& chan : detectorState)
            for (auto& bq : chan)
                bq.reset();
        for (auto& chan : offState)
            for (auto& bq : chan)
                bq.reset();
        for (auto& chan : listenState)
            for (auto& bq : chan)
                bq.reset();
        listenHeld = false;
        clearAuditionSource();
        // Start at threshold so the first transient gets the full attack.
        for (int b = 0; b < NumBands; ++b)
        {
            dynamics[size_t (b)].reset (smoothed[b].dynThresholdDb);
            dynamicOffsetDb[b].store (0.0, std::memory_order_relaxed);
            envelopeDb[b].store (-180.0, std::memory_order_relaxed);
        }
    }

    void setBand (int index, const Band& b) noexcept
    {
        if (index >= 0 && index < NumBands)
            target[index] = b;
    }

    void updateCoefficients (int numSamples) noexcept
    {
        const double blockSeconds = double (std::max (1, numSamples)) / (sr > 0.0 ? sr : 48000.0);
        const double alpha = 1.0 - std::exp (-blockSeconds / smoothingSeconds);
        const double coefAlpha = 1.0 - std::exp (-blockSeconds / coefficientSlewSeconds);

        if (fading && fadeRemaining <= 0)
        {
            active = pending;
            fading = false;
        }

        bool structural = false;
        bool bandStructural[NumBands] = {};
        bool seedOff[NumBands] = {}, warmOn[NumBands] = {}, onOffOnly[NumBands] = {};
        for (int b = 0; b < NumBands; ++b)
        {
            const Band& t = target[b];
            Band& s = smoothed[b];
            const Band before = s;

            const bool shapeSwitch = (s.shape != t.shape) || (s.enabled != t.enabled)
                                     || (s.placement != t.placement);
            // Smoothing the slope would step through intermediate filter orders.
            const bool orderSwitch = (s.slopeDbPerOct != t.slopeDbPerOct);

            const bool canActStructurally = ! fading;

            const bool dynWasOn = s.dynOn;
            s.dynOn         = t.dynOn;
            s.dynThresholdDb = t.dynThresholdDb;
            s.dynAttackMs    = t.dynAttackMs;
            s.dynReleaseMs   = t.dynReleaseMs;
            s.dynKneeDb      = t.dynKneeDb;
            s.dynExternalSidechain = t.dynExternalSidechain;

            if (shapeSwitch)
            {
                onOffOnly[b] = canActStructurally && ! orderSwitch && s.shape == t.shape
                               && s.placement == t.placement;
                if (canActStructurally)
                    s = t;
            }
            else
            {
                s.frequencyHz   = glideLog (s.frequencyHz, t.frequencyHz, alpha);
                s.gainDb        = glide (s.gainDb, t.gainDb, alpha);
                s.q             = glideLog (s.q, t.q, alpha);
                if (canActStructurally || orderSwitch == false)
                    s.slopeDbPerOct = t.slopeDbPerOct;
            }

            if (! s.enabled)
            {
                keepOffFilterCurrent (b);
                seedOff[b] = before.enabled && sameStructure (before, offBand[b]);
            }
            else
            {
                warmOn[b] = ! before.enabled && offLive[b] && sameStructure (offBand[b], s);
                offLive[b] = false;
            }

            const bool dynActive = s.enabled && s.dynOn && shapeUsesGain (s.shape);

            const bool settled = ! shapeSwitch && ! orderSwitch && ! dynActive && s.dynOn == dynWasOn
                && s.frequencyHz == t.frequencyHz && s.gainDb == t.gainDb && s.q == t.q;
            if (! settled || rebuildAll)
            {
                if (dynActive)
                {
                    Band withOffset = s;
                    withOffset.gainDb = dynamicOffsetDb[b].load (std::memory_order_relaxed);
                    proposed[b].build (withOffset, sr);
                }
                else
                {
                    proposed[b].build (s, sr);
                }
                designTarget[b] = proposed[b];
            }

            if (dynActive)
            {
                if (! detectorEverBuilt[b])
                    dynamics[b].reset (s.dynThresholdDb);
                if (! detectorEverBuilt[b] || detectorShape[b] != s.shape)
                {
                    for (auto& chan : detectorState)
                        for (int k = 0; k < sectionsPerBand; ++k)
                            chan[size_t (b * sectionsPerBand + k)].reset();
                    detectorShape[b] = s.shape;
                    detectorEverBuilt[b] = true;
                }
                // The detector still needs its passband at zero gain.
                if (! buildListenDesign (s, sr, detectorDesign[b]))
                {
                    Band neutral = s;
                    neutral.gainDb = kDefaultGainDb;
                    detectorDesign[b].build (neutral, sr);
                }
                dynamics[b].setParams (s.dynThresholdDb, s.gainDb,
                                       s.dynAttackMs, s.dynReleaseMs);
            }
            else
            {
                detectorEverBuilt[b] = false;
                dynamicOffsetDb[b].store (0.0, std::memory_order_relaxed);
                envelopeDb[b].store (-180.0, std::memory_order_relaxed);
            }

            if (shapeSwitch || orderSwitch
                || proposed[b].numSections != slot[active].designs[b].numSections)
            {
                structural = true;
                bandStructural[b] = true;
            }
        }

        if (structural && ! fading)
        {
            pending = 1 - active;
            for (int b = 0; b < NumBands; ++b)
            {
                fadingBand[b] = bandStructural[b];
                slot[pending].designs[b] = bandStructural[b] ? proposed[b] : slot[active].designs[b];
            }
            slot[pending].state = slot[active].state;
            for (int b = 0; b < NumBands; ++b)
            {
                if (! bandStructural[b])
                    continue;
                const bool warm = warmOn[b] && proposed[b].numSections == offDesign[b].numSections;
                if (seedOff[b] && slot[active].designs[b].numSections == offDesign[b].numSections)
                    copyBandState (slot[active].state, offState, b);
                for (int c = 0; c < NumChannels; ++c)
                    for (int k = 0; k < sectionsPerBand; ++k)
                    {
                        Biquad& st = slot[pending].state[size_t (c)][size_t (b * sectionsPerBand + k)];
                        if (warm)
                            st = offState[size_t (c)][size_t (b * sectionsPerBand + k)];
                        else
                            st.reset();
                    }
            }

            bool onOffFade = true;
            for (int b = 0; b < NumBands; ++b)
                onOffFade = onOffFade && (! bandStructural[b] || onOffOnly[b]);
            fadeLen = onOffFade ? toggleFadeLen : structuralFadeLen;
            fading = true;
            fadeRemaining = fadeLen;
        }
        for (int b = 0; b < NumBands; ++b)
        {
            if (fading && (fadingBand[b] || bandStructural[b]))
                continue;
            const bool dynMoving = smoothed[b].dynOn && shapeUsesGain (smoothed[b].shape);
            for (int pass = 0; pass < (fading ? 2 : 1); ++pass)
            {
                auto& live = slot[pass == 0 ? active : pending].designs[b];
                if (rebuildAll || dynMoving || isCutShape (smoothed[b].shape))
                    live = proposed[b];
                else
                    slewToward (live, proposed[b], coefAlpha);
            }
        }

        rebuildAll = false;
        blockFadeStart = fading ? fadeRemaining : 0;
        if (fading)
        {
            if (numSamples > 0)
                fadeRemaining = std::max (0, fadeRemaining - numSamples);
        }
    }

    template <class Observer = std::nullptr_t>
    void process (float* const* channels, int numChannelsIn, int numSamples,
                  float* const* sidechainChannels = nullptr, int numSidechainChannels = 0,
                  int auditionBand = -1, float* const* auditionOut = nullptr,
                  int auditionCapacity = 0,
                  int listenBand = -1, float* const* listenOut = nullptr,
                  int listenCapacity = 0, Observer observe = nullptr) noexcept
    {
        const int chans = std::min (numChannelsIn, NumChannels);

        if (auditionCapacity < numSamples)
        {
            auditionOut = nullptr;
            auditionBand = -1;
        }
        if (listenCapacity < numSamples)
            listenOut = nullptr;

        if (auditionOut == nullptr || auditionBand != auditionLastBand)
            clearAuditionSource();
        if (auditionLastBand >= 0 && ! auditionSourceIsCurrent (auditionLastBand))
            auditionHeld = true;

        const bool ms = chans >= 2;
        if (ms)
            encodeMidSide (channels, numSamples);

        int done = 0;
        while (done < numSamples)
        {
            const int n = std::min (updateInterval, numSamples - done);
            updateCoefficients (n);

            float detectBuf[NumChannels][updateInterval];
            for (int c = 0; c < chans; ++c)
                std::copy (channels[c] + done, channels[c] + done + n, detectBuf[c]);
            for (int c = chans; c < NumChannels; ++c)
                std::fill (detectBuf[c], detectBuf[c] + n, 0.0f);

            const int scChans = sidechainChannels != nullptr
                               ? std::min (numSidechainChannels, NumChannels) : 0;
            float extBuf[NumChannels][updateInterval];
            for (int c = 0; c < scChans; ++c)
                std::transform (sidechainChannels[c] + done, sidechainChannels[c] + done + n,
                                extBuf[c], [] (float x) { return std::isfinite (x) ? x : 0.0f; });
            for (int c = scChans; c < NumChannels; ++c)
                std::fill (extBuf[c], extBuf[c] + n, 0.0f);

            for (int c = 0; c < chans; ++c)
                processChannel (c, channels[c] + done, n);

            if constexpr (! std::is_same_v<Observer, std::nullptr_t>)
                observe (done, n, detectBuf, channels, slot[active].designs, slot[pending].designs,
                         fading ? blockFadeStart : 0, fadeLen);

            if (listenOut != nullptr)
                runListen (channels, chans, n, listenBand, listenOut, done);

            float* auditionPtrs[NumChannels];
            if (auditionOut != nullptr)
                for (int c = 0; c < NumChannels; ++c)
                    auditionPtrs[c] = auditionOut[c] + done;
            runDetectors (detectBuf, extBuf, scChans, chans, n,
                         auditionBand, auditionOut != nullptr ? auditionPtrs : nullptr);

            done += n;
        }

        if (ms)
        {
            decodeMidSide (channels, numSamples);
            if (listenOut != nullptr)
                decodeMidSide (listenOut, numSamples);
        }
    }

    // Halving at encode preserves the level of a centred source.
    static void encodeMidSide (float* const* ch, int n) noexcept
    {
        float* l = ch[0];
        float* r = ch[1];
        for (int i = 0; i < n; ++i)
        {
            const float a = l[i], b = r[i];
            l[i] = 0.5f * (a + b);
            r[i] = 0.5f * (a - b);
        }
    }

    static void decodeMidSide (float* const* ch, int n) noexcept
    {
        float* m = ch[0];
        float* s = ch[1];
        for (int i = 0; i < n; ++i)
        {
            const float a = m[i], b = s[i];
            m[i] = a + b;
            s[i] = a - b;
        }
    }

    void processChannel (int channel, float* samples, int numSamples) noexcept
    {
        if (channel < 0 || channel >= NumChannels || numSamples <= 0)
            return;

        if (! fading || blockFadeStart <= 0)
        {
            runSlot (slot[active], channel, samples, numSamples, true);
            return;
        }

        if (numSamples > int (scratch.size()))
        {
            runSlot (slot[active], channel, samples, numSamples, true);
            return;
        }

        const int n = numSamples;
        std::copy (samples, samples + n, scratch.begin());

        runSlot (slot[active], channel, samples, n, true);
        runSlot (slot[pending], channel, scratch.data(), n, false);

        // The two outputs are correlated, so use a linear crossfade.
        const double elapsed0 = double (fadeLen - blockFadeStart);
        for (int i = 0; i < n; ++i)
        {
            const double g = std::clamp ((elapsed0 + double (i)) / double (fadeLen), 0.0, 1.0);
            samples[i] = float (double (samples[i]) * (1.0 - g) + double (scratch[size_t (i)]) * g);
        }
    }

    double magnitudeDb (double f) const noexcept
    {
        const double w = 2.0 * 3.14159265358979323846 * f / sr;
        const Slot& s = slot[fading ? pending : active];
        double db = 0.0;
        for (int b = 0; b < NumBands; ++b)
            for (int k = 0; k < s.designs[b].numSections; ++k)
                db += 20.0 * std::log10 (std::abs (s.designs[b].sections[k].response (w)) + 1e-300);
        return db;
    }

    const Band& smoothedBand (int index) const noexcept
    {
        return smoothed[size_t (std::clamp (index, 0, NumBands - 1))];
    }

    bool listenIsLive() const noexcept { return listenLastBand >= 0; }

    bool canAudition (int band) const noexcept
    {
        return band >= 0 && band < NumBands && target[band].enabled
               && target[band].dynOn && shapeUsesGain (target[band].shape);
    }

    bool auditionSourceIsCurrent (int band) const noexcept
    {
        return canAudition (band) && auditionLastBand == band && ! auditionHeld
               && auditionSettings.shape == target[band].shape
               && auditionSettings.placement == target[band].placement
               && auditionSettings.dynExternalSidechain == target[band].dynExternalSidechain;
    }

    void clearAuditionSource() noexcept
    {
        auditionLastBand = -1;
        auditionHeld = false;
    }

    float liveDynamicOffsetDb (int index) const noexcept
    {
        if (index < 0 || index >= NumBands)
            return 0.0f;
        return float (dynamicOffsetDb[size_t (index)].load (std::memory_order_relaxed));
    }

    float liveDynamicEnvelopeDb (int index) const noexcept
    {
        if (index < 0 || index >= NumBands)
            return -180.0f;
        return float (envelopeDb[size_t (index)].load (std::memory_order_relaxed));
    }

private:
    using ChannelStates = std::array<std::array<Biquad, NumBands * sectionsPerBand>, NumChannels>;

    struct Slot
    {
        std::array<BandDesign, NumBands> designs {};
        ChannelStates state {};
    };

    static void processStage (Biquad& filter, const Biquad& coeff, float* samples, int n) noexcept
    {
        // Updating the coefficients must preserve the delay state.
        filter.b0 = coeff.b0;
        filter.b1 = coeff.b1;
        filter.b2 = coeff.b2;
        filter.a1 = coeff.a1;
        filter.a2 = coeff.a2;
        for (int i = 0; i < n; ++i)
            samples[i] = float (filter.processSample (double (samples[i])));
    }

    // Advance disabled filters only on the active pass.
    void runSlot (Slot& s, int channel, float* samples, int numSamples, bool offBands) noexcept
    {
        auto& chan = s.state[size_t (channel)];
        for (int b = 0; b < NumBands; ++b)
        {
            if (offBands && offLive[size_t (b)])
                runOffBand (b, channel, samples, numSamples);
            const BandDesign& d = s.designs[b];
            if (! placementUsesChannel (d.placement, channel))
                continue;
            for (int k = 0; k < d.numSections; ++k)
                processStage (chan[size_t (b * sectionsPerBand + k)], d.sections[k], samples, numSamples);
        }
    }

    void runOffBand (int b, int channel, const float* samples, int numSamples) noexcept
    {
        const BandDesign& d = offDesign[size_t (b)];
        if (offPassThrough[size_t (b)] || ! placementUsesChannel (d.placement, channel))
            return;
        auto& chan = offState[size_t (channel)];
        float unheard[updateInterval];
        for (int from = 0; from < numSamples; from += updateInterval)
        {
            const int len = std::min (updateInterval, numSamples - from);
            std::copy (samples + from, samples + from + len, unheard);
            for (int k = 0; k < d.numSections; ++k)
                processStage (chan[size_t (b * sectionsPerBand + k)], d.sections[k], unheard, len);
        }
    }

    void keepOffFilterCurrent (int b) noexcept
    {
        Band quiet = smoothed[size_t (b)];
        quiet.enabled = true;
        if (quiet.dynOn && shapeUsesGain (quiet.shape))
            quiet.gainDb = 0.0;
        const Band& was = offBand[size_t (b)];
        if (offLive[size_t (b)] && ! rebuildAll && sameStructure (was, quiet)
            && was.frequencyHz == quiet.frequencyHz && was.gainDb == quiet.gainDb && was.q == quiet.q)
            return;

        BandDesign d;
        d.build (quiet, sr);
        const bool fits = offLive[size_t (b)] && ! rebuildAll && sameStructure (was, quiet)
                          && d.numSections == offDesign[size_t (b)].numSections;
        if (! fits)
            for (auto& chan : offState)
                for (int k = 0; k < sectionsPerBand; ++k)
                    chan[size_t (b * sectionsPerBand + k)].reset();
        // Unity sections need no warm-up.
        bool passThrough = true;
        for (int k = 0; k < d.numSections; ++k)
        {
            const Biquad& c = d.sections[k];
            passThrough = passThrough && c.b0 == 1.0 && c.b1 == 0.0 && c.b2 == 0.0 && c.a1 == 0.0 && c.a2 == 0.0;
        }
        offPassThrough[size_t (b)] = passThrough;
        offDesign[size_t (b)] = d;
        offBand[size_t (b)] = quiet;
        offLive[size_t (b)] = true;
    }

    static bool sameStructure (const Band& a, const Band& b) noexcept
    {
        return a.shape == b.shape && a.placement == b.placement && a.slopeDbPerOct == b.slopeDbPerOct;
    }

    static void copyBandState (const ChannelStates& from, ChannelStates& to, int b) noexcept
    {
        for (int c = 0; c < NumChannels; ++c)
            for (int k = 0; k < sectionsPerBand; ++k)
                to[size_t (c)][size_t (b * sectionsPerBand + k)] = from[size_t (c)][size_t (b * sectionsPerBand + k)];
    }

    void runListen (float* const* eqd, int chans, int n, int band,
                    float* const* listenOut, int offset) noexcept
    {
        BandDesign fresh;
        bool built = band >= 0 && band < NumBands
                  && buildListenDesign (smoothed[size_t (band)], sr, fresh);
        if (built)
        {
            // On mono hosts, side listen must leave the output untouched.
            bool anyChannel = false;
            for (int c = 0; c < chans && c < NumChannels; ++c)
                anyChannel = anyChannel || placementUsesChannel (fresh.placement, c);
            built = anyChannel;
        }

        if (built)
        {
            if (band != listenLastBand || fresh.numSections != listenLastSections
                || smoothed[size_t (band)].shape != listenLastShape
                || fresh.placement != listenLastPlacement)
                for (auto& chan : listenState)
                    for (auto& bq : chan)
                        bq.reset();
            listenDesign = fresh;
            listenHeld = true;
            listenLastBand = band;
            listenLastSections = fresh.numSections;
            listenLastShape = smoothed[size_t (band)].shape;
            listenLastPlacement = fresh.placement;
        }
        else
        {
            // Keep the last valid design until the fade ends.
            listenLastBand = -1;
            if (! listenHeld)
            {
                for (int c = 0; c < NumChannels; ++c)
                    std::fill (listenOut[c] + offset, listenOut[c] + offset + n, 0.0f);
                return;
            }
        }

        for (int c = 0; c < NumChannels; ++c)
        {
            float* out = listenOut[c] + offset;
            if (c >= chans || ! placementUsesChannel (listenDesign.placement, c))
            {
                std::fill (out, out + n, 0.0f);
                continue;
            }
            std::copy (eqd[c] + offset, eqd[c] + offset + n, out);
            for (int k = 0; k < listenDesign.numSections; ++k)
                processStage (listenState[size_t (c)][size_t (k)], listenDesign.sections[k], out, n);
        }
    }

    void runDetectors (float detectBuf[][updateInterval], float extBuf[][updateInterval],
                       int extChans, int chans, int n,
                       int auditionBand, float* const* auditionOut) noexcept
    {
        // Continue filtering live input with the old detector during a source change.
        if (auditionHeld && auditionOut != nullptr)
        {
            const bool external = auditionSettings.dynExternalSidechain;
            const int srcChans = external ? extChans : chans;
            float (*src)[updateInterval] = external ? extBuf : detectBuf;
            float heldBuf[NumChannels][updateInterval];
            for (int c = 0; c < NumChannels; ++c)
            {
                std::copy (src[c], src[c] + n, heldBuf[c]);
                if (c >= srcChans || (! external && ! placementUsesChannel (auditionDesign.placement, c)))
                    continue;
                for (int k = 0; k < auditionDesign.numSections; ++k)
                    for (int i = 0; i < n; ++i)
                        heldBuf[c][i] = float (auditionState[c][k].processSample (double (heldBuf[c][i])));
            }
            projectAudition (heldBuf, external, auditionDesign.placement, srcChans, chans, n, auditionOut);
        }
        for (int b = 0; b < NumBands; ++b)
        {
            if (! smoothed[b].enabled || ! smoothed[b].dynOn
                || ! shapeUsesGain (smoothed[b].shape))
            {
                if (b == auditionBand && auditionOut != nullptr && ! auditionHeld)
                    for (int c = 0; c < NumChannels; ++c)
                        std::fill (auditionOut[c], auditionOut[c] + n, 0.0f);
                continue;
            }

            const bool useExternal = smoothed[b].dynExternalSidechain;
            const BandDesign& d = detectorDesign[b];
            float (*src)[updateInterval] = useExternal ? extBuf : detectBuf;
            const int srcChans = useExternal ? extChans : chans;

            float chanBuf[NumChannels][updateInterval];
            for (int c = 0; c < NumChannels; ++c)
                std::copy (src[c], src[c] + n, chanBuf[c]);

            for (int c = 0; c < srcChans; ++c)
            {
                if (! useExternal && ! placementUsesChannel (d.placement, c))
                    continue;
                auto& chan = detectorState[size_t (c)];
                for (int k = 0; k < d.numSections; ++k)
                    processStage (chan[size_t (b * sectionsPerBand + k)], d.sections[k], chanBuf[c], n);
            }

            if (b == auditionBand && auditionOut != nullptr && ! auditionHeld)
            {
                projectAudition (chanBuf, useExternal, d.placement, srcChans, chans, n, auditionOut);
                auditionLastBand = b;
                auditionSettings = smoothed[b];
                auditionDesign = d;
                for (int c = 0; c < NumChannels; ++c)
                    for (int k = 0; k < d.numSections; ++k)
                        auditionState[c][k] = detectorState[c][b * sectionsPerBand + k];
            }

            const bool sumMidSide = ! useExternal && d.placement == Placement::stereo;

            double offset = dynamicOffsetDb[size_t (b)].load (std::memory_order_relaxed);
            for (int i = 0; i < n; ++i)
            {
                float combined = 0.0f;
                bool any = false;
                for (int c = 0; c < srcChans; ++c)
                {
                    if (! useExternal && ! placementUsesChannel (d.placement, c))
                        continue;
                    const float lvl = std::abs (chanBuf[c][i]);
                    if (sumMidSide)
                        combined += lvl;
                    else
                        combined = any ? std::max (combined, lvl) : lvl;
                    any = true;
                }
                offset = dynamics[size_t (b)].processSample (combined);
            }
            dynamicOffsetDb[size_t (b)].store (offset, std::memory_order_relaxed);
            envelopeDb[size_t (b)].store (dynamics[size_t (b)].envelopeDb(), std::memory_order_relaxed);
        }
    }

    static void projectAudition (float samples[][updateInterval], bool external, Placement placement,
                                 int srcChans, int chans, int n, float* const* out) noexcept
    {
        if (external && srcChans >= 2 && chans < 2)
        {
            // Mono monitoring keeps the louder signed sample.
            for (int i = 0; i < n; ++i)
            {
                float sample = samples[0][i];
                for (int c = 1; c < srcChans; ++c)
                    if (std::abs (samples[c][i]) > std::abs (sample))
                        sample = samples[c][i];
                for (int c = 0; c < NumChannels; ++c)
                    out[c][i] = sample;
            }
        }
        else if (! external && placement == Placement::stereo && chans >= 2)
        {
            for (int c = 0; c < NumChannels; ++c)
                std::copy (samples[c], samples[c] + n, out[c]);
            decodeMidSide (out, n);
        }
        else
        {
            for (int c = 0; c < NumChannels; ++c)
            {
                // External keys arrive as L/R, internal keys as M/S.
                const int ac = external ? (srcChans >= 2 ? c : 0)
                                        : (placement == Placement::side ? 1 : 0);
                if (ac < srcChans)
                    std::copy (samples[ac], samples[ac] + n, out[c]);
                else
                    std::fill (out[c], out[c] + n, 0.0f);
            }
        }
    }

    static double glide (double cur, double tgt, double a) noexcept
    {
        const double d = tgt - cur;
        if (std::abs (d) < 1.0e-9) return tgt;
        return cur + d * a;
    }
    static double glideLog (double cur, double tgt, double a) noexcept
    {
        if (cur == tgt) return tgt;
        if (cur <= 0.0 || tgt <= 0.0) return tgt;
        const double lc = std::log (cur), lt = std::log (tgt);
        if (std::abs (lt - lc) < 1.0e-9) return tgt;
        return std::exp (lc + (lt - lc) * a);
    }

    double sr = 48000.0;
    std::array<Band, NumBands> target {};
    std::array<Band, NumBands> smoothed {};
    std::array<BandDesign, NumBands> proposed {};
    Slot slot[2];
    std::vector<float> scratch;
    int active = 0, pending = 0;
    bool fading = false;
    std::array<bool, NumBands> fadingBand {};
    bool rebuildAll = true;
    std::array<BandDesign, NumBands> designTarget {};
    int fadeLen = 720, fadeRemaining = 0, blockFadeStart = 0;
    int structuralFadeLen = 720, toggleFadeLen = 2400;

    // Keep disabled filters warm to avoid ringing on re-enable.
    std::array<BandDesign, NumBands> offDesign {};
    std::array<Band, NumBands> offBand {};
    std::array<bool, NumBands> offLive {};
    std::array<bool, NumBands> offPassThrough {};
    ChannelStates offState {};

    std::array<BandDesign, NumBands> detectorDesign {};
    ChannelStates detectorState {};
    std::array<Shape, NumBands> detectorShape {};
    std::array<bool, NumBands> detectorEverBuilt {};
    BandDesign auditionDesign {};
    Band auditionSettings {};
    std::array<std::array<Biquad, sectionsPerBand>, NumChannels> auditionState {};
    int auditionLastBand = -1;
    bool auditionHeld = false;
    BandDesign listenDesign {};
    std::array<std::array<Biquad, sectionsPerBand>, NumChannels> listenState {};
    int listenLastBand = -1, listenLastSections = 0;
    bool listenHeld = false;
    Shape listenLastShape = Shape::bell;
    Placement listenLastPlacement = Placement::stereo;
    std::array<BandDynamics, NumBands> dynamics {};
    std::array<std::atomic<double>, NumBands> dynamicOffsetDb {};
    std::array<std::atomic<double>, NumBands> envelopeDb {};
    static constexpr double smoothingSeconds = 0.035;
    static constexpr double coefficientSlewSeconds = 0.015;
};
}
