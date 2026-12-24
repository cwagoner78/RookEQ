#pragma once

#include "FilterDesign.h"
#include "OutputSaturation.h"
#include "PhaseSwitch.h"
#include <juce_dsp/juce_dsp.h>

namespace rookeq
{
template <int Bands>
class LinearPhase
{
    using Complex = std::complex<float>;
    using Designs = std::array<BandDesign, Bands>;
    static constexpr int steps = 16;

    struct Snapshot
    {
        Designs current {}, next {};
        double fade = 0;
    };

    using Mix = OutputSaturation::Mix;

public:
    LinearPhase (double rate, int maxBlock)
        : order (rate > 120000 ? 15 : rate > 60000 ? 14 : 13),
          size (1 << order), half (size / 2), hop (half / steps), fft (order),
          input (size), regular (size), time (size), bins (size), mid (half + 1), side (half + 1),
          window (size), hann (half), basis (half), overlap (hop), rendered (hop), difference (maxBlock),
          delayed (half + hop), wet (maxBlock), rawWet (maxBlock), saturation (rate),
          leftSwitch (rate), rightSwitch (rate)
    {
        const int radius = half - hop;
        trig.reserve (half + 1);
        for (int k = 0; k <= half; ++k)
        {
            trig.emplace_back (design::pi * k / half);
            const auto edge = std::clamp ((radius - k) / (0.35 * radius), 0.0, 1.0);
            const float w = float (0.5 - 0.5 * std::cos (design::pi * edge));
            window[k] = window[(size - k) % size] = w;
            if (k < radius)
                hann[k] = 0.5 + 0.5 * std::cos (design::pi * k / radius);
        }
    }

    int latency() const noexcept { return half + hop; }

    void reset (bool enabled, float gain) noexcept
    {
        for (auto* buffer : { &input, &regular, &overlap, &rendered })
            std::fill (buffer->begin(), buffer->end(), Complex {});
        std::fill (delayed.begin(), delayed.end(), Mix { 0, 0, gain });
        cursor = position = mixCursor = frame = available = 0;
        leftSwitch.reset (enabled);
        rightSwitch.reset (enabled);
        silent = size;
        filled = 0;
        cached = updating = active = false;
        running = enabled;
        warmup = 0;
    }

    void setRunning (bool requested) noexcept
    {
        const bool needed = requested || ! leftSwitch.isDirect();
        if (needed == running)
            return;
        running = needed;
        if (! running)
            return;
        saturation.restartLinear();
        cached = updating = active = false;
        std::fill (overlap.begin(), overlap.end(), Complex {});
        std::fill (rendered.begin(), rendered.end(), Complex {});
        warmup = std::max (4 * hop, latency() - filled) + leftSwitch.historyLength();
    }

    bool ready() const noexcept { return running && warmup == 0; }
    bool settled (bool linear) const noexcept { return leftSwitch.settled (linear); }

    template <class Source>
    void observe (int offset, int count, const Source& raw, float* const* filtered, int channels,
                  const Designs& current, const Designs& next,
                  int remaining, int fadeLength) noexcept
    {
        const bool stereo = channels == 2;
        for (int i = 0; i < count; ++i)
        {
            const int j = offset + i;
            input[cursor] = { raw[0][i], stereo ? raw[1][i] : 0.0f };
            regular[cursor] = { filtered[0][j], stereo ? filtered[1][j] : 0.0f };
            difference[j] = running ? rendered[position] : Complex {};
            cursor = (cursor + 1) & (size - 1);
            ++position;
            if (running && updating && position % 16 == 0)
                advanceDesign();
            if (position == hop)
            {
                position = 0;
                if (running)
                    render();
                auto& state = history[frame];
                state.current = current;
                state.fade = remaining > 0 ? std::clamp (1.0 - double (remaining - i) / fadeLength, 0.0, 1.0) : 0;
                if (state.fade > 0)
                    state.next = next;
                frame = (frame + 1) % (steps + 1);
                available = std::min (available + 1, steps + 1);
                const int centre = (frame + 1) % (steps + 1);
                if (running)
                    schedule (history[available < steps ? 0 : centre]);
            }
        }
    }

    void setGain (int i, float gain) noexcept { wet[i] = gain; }
    void fadeWet (int i, float gain) noexcept { wet[i] *= gain; }

    void setSaturation (int style, float drive, bool enabled, bool restart) noexcept
    {
        saturation.configure (style, drive, enabled, restart);
    }

    bool saturationRunning() const noexcept { return saturation.running(); }
    bool hasSilentHistory() const noexcept { return silent == size; }

    void captureWet (float* const* audio, int channels, int count) noexcept
    {
        for (int i = 0; i < count; ++i)
            rawWet[i] = { audio[0][i], channels == 2 ? audio[1][i] : 0.0f };
    }

    void finish (float* const* audio, int channels, int count, bool enabled) noexcept
    {
        if (! enabled && silent == size && leftSwitch.settled (true))
        {
            leftSwitch.reset (false);
            rightSwitch.reset (false);
        }
        filled = std::min (latency(), filled + count);
        for (int i = 0; i < count; ++i)
        {
            const auto old = delayed[mixCursor];
            const bool stereo = channels == 2;
            auto& now = delayed[mixCursor];
            now = { audio[0][i], stereo ? audio[1][i] : 0.0f, wet[i], rawWet[i] };
            const auto delta = difference[i];
            if (running && warmup > 0)
                --warmup;
            const bool target = enabled && ready();
            const std::array<float, 2> correction { delta.real() + delta.imag(), delta.real() - delta.imag() };
            std::array<float, 2> direct { now.left, now.right };
            std::array<float, 2> linear { old.left + old.wet * correction[0], old.right + old.wet * correction[1] };
            if (saturation.running())
                saturation.process (direct, linear, now, old, correction, stereo, running);
            // Count the input too, so a hit waiting in the saturation delay prevents a restart.
            const bool quiet = now.left == 0 && direct[0] == 0 && linear[0] == 0
                            && (! stereo || (now.right == 0 && direct[1] == 0 && linear[1] == 0));
            silent = quiet ? std::min (size, silent + 1) : 0;
            audio[0][i] = leftSwitch.process (direct[0], linear[0], target);
            if (stereo)
                audio[1][i] = rightSwitch.process (direct[1], linear[1], target);
            if (++mixCursor == latency())
                mixCursor = 0;
        }
    }

private:
    static bool unchanged (const Designs& a, const Designs& b) noexcept
    {
        for (int i = 0; i < Bands; ++i)
        {
            if (a[i].numSections != b[i].numSections || a[i].placement != b[i].placement)
                return false;
            for (int j = 0; j < a[i].numSections; ++j)
            {
                const auto& x = a[i].sections[j];
                const auto& y = b[i].sections[j];
                if (x.b0 != y.b0 || x.b1 != y.b1 || x.b2 != y.b2 || x.a1 != y.a1 || x.a2 != y.a2)
                    return false;
            }
        }
        return true;
    }

    static std::array<float, 2> response (const Designs& designs, const ResponseTrig& t) noexcept
    {
        double midPower = 1, sidePower = 1;
        for (const auto& band : designs)
        {
            if (band.numSections == 0)
                continue;
            const double power = magnitudeSquared (band, t);
            if (band.placement != Placement::side)
                midPower *= power;
            if (band.placement != Placement::mid)
                sidePower *= power;
        }
        const auto gain = [] (double power) { return std::isfinite (power) ? float (std::sqrt (std::max (0.0, power))) : 0.0f; };
        return { gain (midPower), gain (sidePower) };
    }

    void schedule (const Snapshot& state) noexcept
    {
        const auto hasBands = [] (const Designs& designs)
        {
            return std::any_of (designs.begin(), designs.end(), [] (const auto& b) { return b.numSections > 0; });
        };
        active = hasBands (state.current) || (state.fade > 0 && hasBands (state.next));
        updating = active && (! cached || state.fade != last.fade
                   || ! unchanged (state.current, last.current)
                   || (state.fade > 0 && ! unchanged (state.next, last.next)));
        if (! updating)
            return;
        last = state;
        firstBin = 0;
        cached = true;
    }

    void advanceDesign() noexcept
    {
        const int end = 3 * hop / 4;
        if (position <= end)
        {
            const int limit = (half + 1) * position / end;
            designBins (last, firstBin, limit);
            firstBin = limit;
        }
        if (position == end)
        {
            fft.perform (bins.data(), time.data(), true);
            for (int j = 0; j < size; ++j)
                time[j] *= window[j];
            for (int b = 0; b < Bands; ++b)
            {
                const auto& a = last.current[b];
                const auto& next = last.next[b];
                if (last.fade == 0 || (a.placement == next.placement && notchCosine (a) == notchCosine (next)))
                    constrainNotch (a, 1);
                else
                {
                    constrainNotch (a, 1 - last.fade);
                    constrainNotch (next, last.fade);
                }
            }
        }
        if (position == 7 * hop / 8)
        {
            fft.perform (time.data(), bins.data(), false);
            for (int k = 0; k <= half; ++k)
            {
                const auto mirror = std::conj (bins[(size - k) % size]);
                mid[k] = 0.5f * (bins[k] + mirror);
                side[k] = Complex (0, -0.5f) * (bins[k] - mirror);
            }
            updating = false;
        }
    }

    static double notchCosine (const BandDesign& band) noexcept
    {
        const auto& c = band.sections[0];
        if (band.numSections != 1 || c.b0 != c.b2 || c.a1 != c.b1 || std::abs (c.b1) >= 2 * c.b0)
            return 2;
        return -c.b1 / (2 * c.b0);
    }

    void constrainNotch (const BandDesign& band, double amount) noexcept
    {
        const double cosine = notchCosine (band);
        if (! (std::abs (cosine) < 1) || amount == 0)
            return;

        double prev = 1, value = cosine, norm = 1;
        double m = time[0].real(), s = time[0].imag();
        for (int j = 1; j < half - hop; ++j)
        {
            const auto pair = time[j] + time[size - j];
            m += value * pair.real();
            s += value * pair.imag();
            basis[j] = value * hann[j];
            norm += 2 * value * basis[j];
            const double next = 2 * cosine * value - prev;
            prev = value;
            value = next;
        }
        const Complex correction { band.placement == Placement::side ? 0.0f : float (m * amount / norm),
                                   band.placement == Placement::mid ? 0.0f : float (s * amount / norm) };
        time[0] -= correction;
        for (int j = 1; j < half - hop; ++j)
        {
            const auto step = float (basis[j]) * correction;
            time[j] -= step;
            time[size - j] -= step;
        }
    }

    void designBins (const Snapshot& state, int begin, int end) noexcept
    {
        for (int k = begin; k < end; ++k)
        {
            auto h = response (state.current, trig[k]);
            if (state.fade > 0)
            {
                const auto b = response (state.next, trig[k]);
                for (int c = 0; c < 2; ++c)
                    h[c] += float (state.fade) * (b[c] - h[c]);
            }
            bins[k] = bins[(size - k) % size] = { h[0], h[1] };
        }
    }

    void render() noexcept
    {
        if (active)
        {
            std::copy (input.begin() + cursor, input.end(), time.begin());
            std::copy_n (input.begin(), cursor, time.end() - cursor);
            fft.perform (time.data(), bins.data(), false);
            for (int k = 0; k <= half; ++k)
            {
                const int other = (size - k) % size;
                const auto mirror = std::conj (bins[other]);
                const auto m = 0.5f * (bins[k] + mirror) * mid[k];
                const auto s = 0.5f * (bins[k] - mirror) * side[k];
                bins[k] = m + s;
                if (other != k)
                    bins[other] = std::conj (m - s);
            }
            fft.perform (bins.data(), time.data(), true);
        }
        for (int k = 0; k < hop; ++k)
        {
            const int j = half - hop + k;
            const auto delta = [&] (int index)
            {
                if (! active)
                    return Complex {};
                return time[index] - regular[(cursor + index) & (size - 1)];
            };
            const auto a = overlap[k];
            rendered[k] = a + (delta (j) - a) * (float (k) / hop);
            overlap[k] = delta (j + hop);
        }
    }

    const int order, size, half, hop;
    juce::dsp::FFT fft;
    std::vector<Complex> input, regular, time, bins, mid, side;
    std::vector<float> window;
    std::vector<double> hann, basis;
    std::vector<Complex> overlap, rendered, difference;
    std::vector<Mix> delayed;
    std::vector<float> wet;
    std::vector<std::array<float, 2>> rawWet;
    OutputSaturation saturation;
    std::vector<ResponseTrig> trig;
    PhaseSwitch leftSwitch, rightSwitch;
    std::array<Snapshot, steps + 1> history;
    Snapshot last;
    int cursor = 0, position = 0, mixCursor = 0, frame = 0, available = 0;
    int firstBin = 0, warmup = 0, filled = 0, silent = 0;
    bool cached = false, updating = false, active = false, running = false;
};
}
