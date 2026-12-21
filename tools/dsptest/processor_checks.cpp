void diagnosticsChecks (int&, int&);

#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "plugin/PluginProcessor.h"
#include "plugin/PluginEditor.h"

struct RookEQEditorTestAccess
{
    static RookEQEditor* createEditor (RookEQProcessor& p)
    { return new RookEQEditor (p, {}); }
};

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

namespace
{
void setParam (RookEQProcessor& p, const juce::String& id, float value)
{
    auto* param = p.state().getParameter (id);
    jassert (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

bool applyMonoLayout (RookEQProcessor& p)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::mono());
    layout.inputBuses.add (juce::AudioChannelSet::disabled());
    layout.outputBuses.add (juce::AudioChannelSet::mono());
    return p.setBusesLayout (layout);
}

bool applyHostLayout (RookEQProcessor& p)
{
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    return p.setBusesLayout (layout);
}

void prepareLikeHost (RookEQProcessor& p, double sampleRate, int blockSize)
{
    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
}

void configureDynamicBell (RookEQProcessor& p)
{
    setParam (p, "b1_on", 1.0f);
    setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
    setParam (p, "b1_freq", 1000.0f);
    setParam (p, "b1_gain", 0.0f);
    setParam (p, "b1_q", 1.0f);
    setParam (p, "b1_dynon", 1.0f);
    setParam (p, "b1_dynext", 1.0f);
    setParam (p, "b1_dynthresh", -26.0f);
    setParam (p, "b1_dynknee", 0.0f);
    setParam (p, "b1_dynattack", 1.0f);
    setParam (p, "b1_dynrelease", 10.0f);
    setParam (p, "ingain", 0.0f);
    setParam (p, "outgain", 0.0f);
}

void fill (juce::AudioBuffer<float>& b, int n, double& phase, double sr,
           float mainAmp, float scAmp)
{
    const double step = 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
    for (int i = 0; i < n; ++i)
    {
        const float s = float (std::sin (phase));
        phase += step;
        b.getWritePointer (0)[i] = s * mainAmp;
        b.getWritePointer (1)[i] = s * mainAmp;
        if (b.getNumChannels() >= 4)
        {
            b.getWritePointer (2)[i] = s * scAmp;
            b.getWritePointer (3)[i] = s * scAmp;
        }
    }
}

constexpr int kTotalSamples = 4096;
constexpr int kMeasureTail  = 1024;

float auditionPeakAtTrim (RookEQProcessor& p, float trimDb, int prepared, int hostBlock)
{
    setParam (p, "ingain", trimDb);

    juce::AudioBuffer<float> buf (4, hostBlock);
    juce::MidiBuffer midi;
    double phase = 0.0;
    float peak = 0.0f;

    for (int done = 0; done < kTotalSamples; done += hostBlock)
    {
        const int n = juce::jmin (hostBlock, kTotalSamples - done);
        buf.clear();
        fill (buf, n, phase, 48000.0, 0.001f, 0.5f);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 4, n);
        p.processBlock (view, midi);

        if (done + n > kTotalSamples - kMeasureTail)
        {
            const int from = juce::jmax (0, kTotalSamples - kMeasureTail - done);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = from; i < n; ++i)
                    peak = juce::jmax (peak, std::abs (view.getReadPointer (ch)[i]));
        }
    }

    juce::ignoreUnused (prepared);
    return peak;
}

std::vector<int> callbackLengths (int hostBlock)
{
    std::vector<int> lens;
    for (int done = 0; done < kTotalSamples; done += hostBlock)
        lens.push_back (juce::jmin (hostBlock, kTotalSamples - done));
    return lens;
}

std::vector<int> splitLengths (int prepared, int hostBlock)
{
    std::vector<int> lens;
    for (int total : callbackLengths (hostBlock))
        for (int off = 0; off < total; off += prepared)
            lens.push_back (total > prepared ? juce::jmin (prepared, total - off) : total);
    return lens;
}

std::vector<float> renderSpan (int prepared, const std::vector<int>& blockLens, bool withAudition)
{
    RookEQProcessor p;
    if (! applyHostLayout (p))
        return {};
    prepareLikeHost (p, 48000.0, prepared);
    configureDynamicBell (p);
    p.auditionBand.store (withAudition ? 0 : -1);

    std::vector<float> out;
    out.reserve (size_t (kTotalSamples) * 2);

    int widest = 0;
    for (int n : blockLens)
        widest = juce::jmax (widest, n);

    juce::AudioBuffer<float> buf (4, juce::jmax (1, widest));
    juce::MidiBuffer midi;
    double phase = 0.0;

    for (const int n : blockLens)
    {
        buf.clear();
        fill (buf, n, phase, 48000.0, 0.001f, 0.5f);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 4, n);
        p.processBlock (view, midi);

        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
                out.push_back (view.getReadPointer (ch)[i]);
    }

    return out;
}

std::vector<int> raggedLengths (int prepared, bool preSplit)
{
    const int pattern[] = { 1000, 17, 256, 513, 64, 1, 777, 255, 257, 16 };
    std::vector<int> lens;
    int done = 0;
    for (int i = 0; done < kTotalSamples * 2; ++i)
    {
        const int total = juce::jmin (pattern[i % 10], kTotalSamples * 2 - done);
        for (int off = 0; off < total; off += prepared)
        {
            if (! preSplit || total <= prepared) { lens.push_back (total); break; }
            lens.push_back (juce::jmin (prepared, total - off));
        }
        done += total;
    }
    return lens;
}

std::vector<float> renderAutomated (int prepared, const std::vector<int>& blockLens, bool withAudition)
{
    RookEQProcessor p;
    if (! applyHostLayout (p))
        return {};
    prepareLikeHost (p, 48000.0, prepared);
    configureDynamicBell (p);
    setParam (p, "b1_gain", 6.0f);
    p.auditionBand.store (withAudition ? 0 : -1);

    struct Event { int at; const char* id; float value; };
    const Event events[] = { { 1017, "bypass", 1.0f },
                             { 3156, "bypass", 0.0f },
                             { 4173, "b1_freq", 3000.0f },
                             { 5007, "b1_gain", -9.0f } };
    size_t next = 0;

    std::vector<float> out;
    out.reserve (size_t (kTotalSamples) * 4);

    juce::AudioBuffer<float> buf (4, 1024);
    juce::MidiBuffer midi;
    double phase = 0.0;
    int pos = 0;

    for (const int n : blockLens)
    {
        while (next < std::size (events) && events[next].at <= pos)
        {
            setParam (p, events[next].id, events[next].value);
            ++next;
        }

        buf.clear();
        fill (buf, n, phase, 48000.0, 0.25f, 0.5f);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 4, n);
        p.processBlock (view, midi);

        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
                out.push_back (view.getReadPointer (ch)[i]);
        pos += n;
    }

    return next == std::size (events) ? out : std::vector<float> {};
}

float spanPeak (const std::vector<float>& s)
{
    float peak = 0.0f;
    for (float v : s)
        if (std::isfinite (v))
            peak = juce::jmax (peak, std::abs (v));
    return peak;
}

struct ListenRun { std::vector<float> l, r; };

ListenRun renderListen (const std::function<void (RookEQProcessor&)>& setup, double freq,
                        int total, int listenAt, int releaseAt, bool leftOnly = false,
                        int bypassAt = -1, int switchAt = -1, int switchTo = 1,
                        bool mono = false, double sr = 48000.0)
{
    ListenRun run;
    RookEQProcessor p;
    if (mono ? ! applyMonoLayout (p) : ! applyHostLayout (p))
        return run;
    setParam (p, "ingain", 0.0f);
    setParam (p, "outgain", 0.0f);
    setParam (p, "b1_on", 1.0f);
    setup (p);
    prepareLikeHost (p, sr, 256);

    const int chans = mono ? 1 : 4;
    juce::AudioBuffer<float> buf (chans, 256);
    juce::MidiBuffer midi;
    double phase = 0.0;
    const double step = 2.0 * juce::MathConstants<double>::pi * freq / sr;
    for (int done = 0; done < total; done += 256)
    {
        if (listenAt >= 0 && done == listenAt)   p.listenBand.store (0);
        if (releaseAt >= 0 && done == releaseAt) p.listenBand.store (-1);
        if (switchAt >= 0 && done == switchAt)   p.listenBand.store (switchTo);
        if (bypassAt >= 0 && done == bypassAt)   setParam (p, "bypass", 1.0f);
        buf.clear();
        for (int i = 0; i < 256; ++i)
        {
            const float x = 0.5f * float (std::sin (phase));
            phase += step;
            buf.getWritePointer (0)[i] = x;
            if (! mono)
                buf.getWritePointer (1)[i] = leftOnly ? 0.0f : x;
        }
        p.processBlock (buf, midi);
        for (int i = 0; i < 256; ++i)
        {
            run.l.push_back (buf.getReadPointer (0)[i]);
            run.r.push_back (buf.getReadPointer (mono ? 0 : 1)[i]);
        }
    }
    return run;
}

double rmsDb (const std::vector<float>& v, size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < v.size(); ++i)
        sum += double (v[i]) * double (v[i]);
    return 10.0 * std::log10 (sum / double (v.size() - from) + 1e-30);
}

enum class AuditionEvent { holdFirst, holdSecond, normal, release, switchBand, bypass, reset, prepare,
                          bypassCycle, resetWithMain, normalReset };

ListenRun renderAuditionEvent (AuditionEvent event, double sr, bool ragged, float outputTrimDb = 0.0f)
{
    constexpr int eventAt = 4096, total = eventAt + 6144;
    ListenRun run;
    RookEQProcessor p;
    if (! applyHostLayout (p)) return run;
    configureDynamicBell (p);
    setParam (p, "outgain", outputTrimDb);
    setParam (p, "b2_on", 1.0f);
    setParam (p, "b2_freq", 4200.0f);
    setParam (p, "b2_gain", 0.0f);
    setParam (p, "b2_dynon", 1.0f);
    setParam (p, "b2_dynext", 1.0f);
    prepareLikeHost (p, sr, 256);
    p.auditionBand.store (event == AuditionEvent::normal || event == AuditionEvent::normalReset ? -1
                        : event == AuditionEvent::holdSecond ? 1 : 0);
    const int pattern[] = { 17, 777, 1, 64, 513, 255, 1000 };
    juce::AudioBuffer<float> buf (4, 1000);
    juce::MidiBuffer midi;
    for (int done = 0, callback = 0; done < total; ++callback)
    {
        if (done == eventAt)
        {
            if (event == AuditionEvent::release || event == AuditionEvent::reset
                || event == AuditionEvent::prepare || event == AuditionEvent::resetWithMain)
                p.auditionBand.store (-1);
            if (event == AuditionEvent::switchBand) p.auditionBand.store (1);
            if (event == AuditionEvent::bypass || event == AuditionEvent::bypassCycle)
                setParam (p, "bypass", 1.0f);
            if (event == AuditionEvent::reset || event == AuditionEvent::resetWithMain
                || event == AuditionEvent::normalReset)
                p.reset();
            if (event == AuditionEvent::prepare) prepareLikeHost (p, sr, 256);
        }
        int n = std::min (ragged ? pattern[callback % std::size (pattern)] : 256, total - done);
        if (done < eventAt) n = std::min (n, eventAt - done);
        if (event == AuditionEvent::bypassCycle)
        {
            if (done == eventAt + 4096) p.auditionBand.store (-1);
            if (done == eventAt + 4608) setParam (p, "bypass", 0.0f);
            for (int at : { eventAt + 4096, eventAt + 4608 })
                if (done < at) n = std::min (n, at - done);
        }
        buf.clear();
        for (int i = 0; i < n; ++i)
        {
            if (done >= eventAt && (event == AuditionEvent::reset || event == AuditionEvent::prepare))
                continue;
            if (event == AuditionEvent::bypassCycle && done >= eventAt + 4608)
                continue;
            const double t = double (done + i) / sr;
            const float main = float (0.12 * std::sin (2.0 * juce::MathConstants<double>::pi * 293.0 * t));
            const bool silentKey = done >= eventAt && (event == AuditionEvent::resetWithMain
                                                       || event == AuditionEvent::normalReset);
            const float key = silentKey ? 0.0f : float (0.42 * std::sin (2.0 * juce::MathConstants<double>::pi
                                                                      * (317.0 * t + 17000.0 * t * t)));
            buf.setSample (0, i, main); buf.setSample (1, i, main);
            buf.setSample (2, i, key);  buf.setSample (3, i, key);
        }
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 4, n);
        p.processBlock (view, midi);
        for (int i = 0; i < n; ++i)
        {
            run.l.push_back (view.getSample (0, i));
            run.r.push_back (view.getSample (1, i));
        }
        done += n;
    }
    return run;
}
struct AuditionSourceEdit
{
    const char* label;
    const char* parameter;
    float before, after;
    bool external, remainsValid;
};

enum class SourceRender { held, normal, oldSource, newSource };
enum class SourceFollowup { none, release, restore };

ListenRun renderAuditionSourceEdit (const AuditionSourceEdit& edit, SourceRender mode,
                                   double sr, bool ragged, bool mono,
                                   SourceFollowup followup = SourceFollowup::none)
{
    constexpr int eventAt = 4096, total = eventAt + 12288;
    ListenRun run;
    RookEQProcessor p;
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (layout.inputBuses[0]);
    if (! p.setBusesLayout (layout)) return run;
    configureDynamicBell (p);
    setParam (p, "b1_dynext", edit.external ? 1.0f : 0.0f);
    setParam (p, edit.parameter, mode == SourceRender::newSource ? edit.after : edit.before);
    prepareLikeHost (p, sr, 256);
    p.auditionBand.store (mode == SourceRender::normal ? -1 : 0);
    const int chans = mono ? 1 : 2;
    const int pattern[] = { 17, 777, 1, 64, 513, 255, 1000 };
    juce::AudioBuffer<float> buf (chans + 2, 1000);
    juce::MidiBuffer midi;
    const int followupAt = eventAt + int (0.005 * sr);
    for (int done = 0, callback = 0; done < total; ++callback)
    {
        if (done == eventAt && (mode == SourceRender::held || mode == SourceRender::normal))
            setParam (p, edit.parameter, edit.after);
        if (done == followupAt)
        {
            if (followup == SourceFollowup::release && mode == SourceRender::held)
                p.auditionBand.store (-1);
            if (followup == SourceFollowup::restore && (mode == SourceRender::held || mode == SourceRender::normal))
                setParam (p, edit.parameter, edit.before);
        }
        int n = std::min (ragged ? pattern[callback % std::size (pattern)] : 256, total - done);
        if (done < eventAt) n = std::min (n, eventAt - done);
        if (done < followupAt && followup != SourceFollowup::none) n = std::min (n, followupAt - done);
        for (int i = 0; i < n; ++i)
        {
            const double t = double (done + i) / sr;
            const double tau = 2.0 * juce::MathConstants<double>::pi;
            buf.setSample (0, i, float (0.21 * std::sin (tau * (593.0 * t + 4100.0 * t * t))));
            if (! mono) buf.setSample (1, i, float (0.16 * std::cos (tau * (811.0 * t + 7200.0 * t * t))));
            buf.setSample (chans, i, float (0.42 * std::sin (tau * (317.0 * t + 17000.0 * t * t))));
            buf.setSample (chans + 1, i, float (0.31 * std::cos (tau * (467.0 * t + 11000.0 * t * t))));
        }
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), chans + 2, n);
        p.processBlock (view, midi);
        for (int i = 0; i < n; ++i)
        {
            run.l.push_back (view.getSample (0, i));
            run.r.push_back (view.getSample (chans - 1, i));
        }
        done += n;
    }
    return run;
}

void auditionSourceChecks (int& checks, int& failures)
{
    const AuditionSourceEdit edits[] = {
        { "band off", "b1_on", 1.0f, 0.0f, true, false },
        { "dynamics off", "b1_dynon", 1.0f, 0.0f, true, false },
        { "cut shape", "b1_shape", float (int (rookeq::Shape::bell)), float (int (rookeq::Shape::lowCut)), false, false },
        { "shelf shape", "b1_shape", float (int (rookeq::Shape::bell)), float (int (rookeq::Shape::lowShelf)), true, true },
        { "external to internal", "b1_dynext", 1.0f, 0.0f, true, true },
        { "internal to external", "b1_dynext", 0.0f, 1.0f, false, true },
        { "stereo to mid", "b1_place", 0.0f, 1.0f, false, true },
        { "mid to side", "b1_place", 1.0f, 2.0f, false, true },
        { "side to stereo", "b1_place", 2.0f, 0.0f, false, true }
    };
    constexpr int eventAt = 4096, total = eventAt + 12288;
    for (double sr : { 48000.0, 96000.0 })
        for (bool ragged : { false, true })
            for (bool mono : { false, true })
                for (const auto& edit : edits)
                    for (auto followup : { SourceFollowup::none, SourceFollowup::release, SourceFollowup::restore })
                    {
                        const auto actual = renderAuditionSourceEdit (edit, SourceRender::held, sr, ragged, mono, followup);
                        const auto old = renderAuditionSourceEdit (edit, SourceRender::oldSource, sr, ragged, mono, followup);
                        const auto normal = renderAuditionSourceEdit (edit, SourceRender::normal, sr, ragged, mono, followup);
                        const auto next = followup == SourceFollowup::restore ? old
                            : edit.remainsValid && followup != SourceFollowup::release
                              ? renderAuditionSourceEdit (edit, SourceRender::newSource, sr, ragged, mono, followup) : normal;
                        double fadeError = 0.0, settledError = 0.0, stepExcess = 0.0;
                        if (actual.l.size() != total || old.l.size() != total
                            || normal.l.size() != total || next.l.size() != total)
                            fadeError = settledError = 1.0;
                        else
                            for (int i = eventAt; i < total; ++i)
                                for (int ch = 0; ch < (mono ? 1 : 2); ++ch)
                                {
                                    const auto& got = ch == 0 ? actual.l : actual.r;
                                    const auto& previous = ch == 0 ? old.l : old.r;
                                    const auto& main = ch == 0 ? normal.l : normal.r;
                                    const auto& final = ch == 0 ? next.l : next.r;
                                    const double mix = std::max (0.0, 1.0 - double (i - eventAt + 1) / (0.015 * sr));
                                    if (i < eventAt + int (0.015 * sr))
                                        fadeError = worseOf (fadeError, std::abs (got[size_t (i)]
                                            - (previous[size_t (i)] * mix + main[size_t (i)] * (1.0 - mix))));
                                    if (i >= eventAt + int (0.08 * sr))
                                        settledError = worseOf (settledError, std::abs (double (got[size_t (i)]) - final[size_t (i)]));
                                    if (! mono && i > eventAt + int (0.015 * sr) + 2 && i < eventAt + int (0.05 * sr))
                                    {
                                        const auto at = size_t (i), prev = at - 1;
                                        const double limit = std::max (std::abs (double (main[at]) - main[prev]),
                                                                       std::abs (double (final[at]) - final[prev]))
                                                             + std::abs (double (final[prev]) - main[prev]) / (0.015 * sr);
                                        stepExcess = worseOf (stepExcess, std::abs (double (got[at]) - got[prev]) - limit);
                                    }
                                }
                        const bool ok = fadeError < 2.0e-5 && settledError < 2.0e-5 && stepExcess < 2.0e-5;
                        ++checks;
                        if (! ok) ++failures;
                        std::printf ("%s: held audition %s @ %.0f Hz %s %s %s (fade %.8g, settled %.8g, step excess %.8g)\n",
                                     ok ? "PASS" : "FAIL", edit.label, sr, ragged ? "ragged" : "regular",
                                     mono ? "mono" : "stereo", followup == SourceFollowup::none ? "held"
                                     : followup == SourceFollowup::release ? "released at 5ms" : "restored at 5ms",
                                     fadeError, settledError, stepExcess);
                    }
}

std::vector<float> renderTrimStep (double sr, int prepared, const std::vector<int>& pattern,
                                   const char* parameter, float fromDb, float toDb)
{
    auto processor = std::make_unique<RookEQProcessor>();
    if (! applyHostLayout (*processor)) return {};
    setParam (*processor, parameter, fromDb);
    prepareLikeHost (*processor, sr, prepared);
    setParam (*processor, parameter, toDb);
    const int total = int (0.1 * sr);
    juce::AudioBuffer<float> buffer (4, 2048);
    juce::MidiBuffer midi;
    std::vector<float> output;
    output.reserve (size_t (total) * 4);
    int done = 0, blockIndex = 0;
    while (done < total)
    {
        const int n = std::min (pattern[size_t (blockIndex++) % pattern.size()], total - done);
        for (int i = 0; i < n; ++i)
        {
            buffer.setSample (0, i, 0.25f);
            buffer.setSample (1, i, -0.125f);
            buffer.setSample (2, i, 0.31f);
            buffer.setSample (3, i, -0.17f);
        }
        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 4, n);
        processor->processBlock (view, midi);
        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 4; ++ch)
                output.push_back (view.getSample (ch, i));
        done += n;
    }
    return output;
}

int trimTimingProbe()
{
    std::printf ("rate,prepared,blocks,parameter,from_db,to_db,half_ms,near_target_ms,stereo_error,sidechain_error\n");
    const std::vector<std::vector<int>> patterns = { { 32 }, { 64 }, { 512 }, { 2048 }, { 1, 17, 63, 257, 1024, 5, 511 } };
    int invalid = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (int prepared : { 64, 2048 })
            for (size_t pattern = 0; pattern < patterns.size(); ++pattern)
                for (const char* parameter : { "ingain", "outgain" })
                    for (int step = 0; step < 4; ++step)
                    {
                        const float fromDb = step == 1 ? -12.0f : step == 2 ? -72.0f : 0.0f;
                        const float toDb = step == 0 ? -12.0f : step == 1 ? 6.0f : step == 2 ? 0.0f : -72.0f;
                        const auto output = renderTrimStep (sr, prepared, patterns[pattern], parameter, fromDb, toDb);
                        const double from = fromDb <= -72.0f ? 0.0 : std::pow (10.0, double (fromDb) / 20.0);
                        const double to = toDb <= -72.0f ? 0.0 : std::pow (10.0, double (toDb) / 20.0);
                        int half = -1, near = -1;
                        double stereoError = 0.0, sidechainError = 0.0;
                        bool finite = ! output.empty();
                        for (size_t i = 0; i + 3 < output.size(); i += 4)
                        {
                            const double fraction = (double (output[i]) / 0.25 - from) / (to - from);
                            if (half < 0 && fraction >= 0.5) half = int (i / 4);
                            if (near < 0 && fraction >= 0.99) near = int (i / 4);
                            stereoError = worseOf (stereoError, std::abs (double (output[i]) + 2.0 * output[i + 1]));
                            sidechainError = worseOf (sidechainError, std::abs (double (output[i + 2]) - double (0.31f)));
                            sidechainError = worseOf (sidechainError, std::abs (double (output[i + 3]) - double (-0.17f)));
                            for (size_t ch = 0; ch < 4; ++ch) finite = finite && std::isfinite (output[i + ch]);
                        }
                        if (! finite || half < 0 || near < 0 || stereoError > 1.0e-6 || sidechainError > 1.0e-6) ++invalid;
                        std::printf ("%.0f,%d,%s,%s,%.0f,%.0f,%.9f,%.9f,%.9g,%.9g\n", sr, prepared,
                                     pattern == 0 ? "32" : pattern == 1 ? "64" : pattern == 2 ? "512" : pattern == 3 ? "2048" : "ragged",
                                     parameter, fromDb, toDb, 1000.0 * double (half + 1) / sr,
                                     1000.0 * double (near + 1) / sr, stereoError, sidechainError);
                    }
    std::fprintf (stderr, "Invalid measurement cases: %d\n", invalid);
    return invalid == 0 ? 0 : 1;
}

int renderedTailProbe()
{
    struct Case { const char* name; int shape; double hz, gain, q, slope; int bands; };
    const Case cases[] = {
        { "off", 0, 20, 30, 40, 12, 0 },
        { "flat", 0, 20, 0, 40, 12, 1 },
        { "bell_boost", 0, 20, 30, 40, 12, 1 },
        { "bell_cut", 0, 20, -30, 40, 12, 1 },
        { "low_shelf", 1, 20, 30, 40, 12, 1 },
        { "high_shelf", 2, 20, 30, 40, 12, 1 },
        { "tilt", 3, 20, 30, 40, 12, 1 },
        { "notch", 4, 20, 0, 40, 12, 1 },
        { "band_pass", 5, 20, 0, 40, 12, 1 },
        { "low_cut", 6, 20, 0, 40, 12, 1 },
        { "high_cut", 7, 20, 0, 40, 12, 1 },
        { "old_fixture", 6, 40, 0, 40, 12, 1 },
        { "low_q_low_cut", 6, 20, 0, 0.025, 12, 1 },
        { "low_q_high_cut", 7, 20, 0, 0.025, 12, 1 },
        { "six_db_low_q", 6, 20, 0, 0.025, 6, 1 },
        { "six_db_high_q", 7, 20, 0, 40, 6, 1 },
        { "steep_high_cut", 7, 20, 0, 40, 96, 1 },
        { "two_high_cuts", 7, 20, 0, 40, 12, 2 },
        { "twelve_high_cuts", 7, 20, 0, 40, 12, 12 },
        { "midrange_bell", 0, 1000, 12, 8, 12, 1 },
        { "hand_bell", 0, 100, 30, 40, 12, 1 },
        { "high_bell", 0, 20000, 30, 40, 12, 1 },
        { "high_cutoff", 7, 20000, 0, 40, 12, 1 },
    };
    int invalid = 0;
    std::puts ("sr,case,excitation,callback,bands,shape,hz,gain_db,q,slope,reported_s,pole_60_s,tail_peak,last_60_s,last_120_s,after_report_db,end_db,censored_60,censored_120,measured_s");
    for (double sr : { 32000.0, 48000.0, 96000.0 })
        for (const auto& c : cases)
            for (bool tone : { false, true })
                for (bool ragged : { false, true })
                {
                    RookEQProcessor p;
                    if (! applyHostLayout (p)) return 1;
                    for (int band = 1; band <= c.bands; ++band)
                    {
                        const auto id = "b" + juce::String (band) + "_";
                        setParam (p, id + "on", 1.0f);
                        setParam (p, id + "shape", float (c.shape));
                        setParam (p, id + "freq", float (c.hz));
                        setParam (p, id + "gain", float (c.gain));
                        setParam (p, id + "q", float (c.q));
                        setParam (p, id + "slope", float (c.slope));
                    }
                    prepareLikeHost (p, sr, 256);
                    rookeq::Band b;
                    b.shape = rookeq::Shape (c.shape);
                    b.frequencyHz = p.state().getRawParameterValue ("b1_freq")->load();
                    b.gainDb = p.state().getRawParameterValue ("b1_gain")->load();
                    b.q = p.state().getRawParameterValue ("b1_q")->load();
                    b.slopeDbPerOct = p.state().getRawParameterValue ("b1_slope")->load();
                    b.enabled = c.bands > 0;
                    rookeq::BandDesign design;
                    design.build (b, sr);
                    double radius = 0.0;
                    for (int k = 0; k < design.numSections; ++k)
                    {
                        const auto& s = design.sections[k];
                        const auto disc = std::sqrt (std::complex<double> (s.a1 * s.a1 - 4.0 * s.a2, 0.0));
                        radius = std::max ({ radius, std::abs ((-s.a1 + disc) * 0.5), std::abs ((-s.a1 - disc) * 0.5) });
                    }
                    const double pole60 = radius > 0.0 && radius < 1.0 ? std::log (0.001) / (sr * std::log (radius)) : 0.0;
                    const double report = p.getTailLengthSeconds();
                    if (! std::isfinite (report) || report < 0.0 || report > 300.0) return 1;
                    const int warm = int (sr / 4), excite = tone ? int (4 * sr) : 1;
                    const int count = int (std::ceil (std::max (30.0, report + 1.0) * sr));
                    std::vector<float> tail (size_t (count), 0.0f);
                    juce::AudioBuffer<float> buffer (4, 2048);
                    juce::MidiBuffer midi;
                    const double level = c.bands == 12 ? 1.0e-18 : 0.01;
                    const double hz = std::min (b.frequencyHz, sr * 0.49);
                    const int pattern[] = { 17, 511, 64, 2048, 3, 257 };
                    int callback = 0;
                    double peak = 0.0, after = 0.0, end = 0.0;
                    for (int done = -warm - excite; done < count;)
                    {
                        int n = std::min (ragged ? pattern[callback++ % std::size (pattern)] : 256, count - done);
                        if (done < -excite) n = std::min (n, -excite - done);
                        else if (done < 0) n = std::min (n, -done);
                        buffer.clear();
                        for (int i = 0; i < n; ++i)
                            if (done + i >= -excite && done + i < 0)
                            {
                                const double x = level * (tone ? std::cos (2.0 * juce::MathConstants<double>::pi * hz * (done + i) / sr) : 1.0);
                                buffer.setSample (0, i, float (x));
                                buffer.setSample (1, i, float (x));
                            }
                        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 4, n);
                        p.processBlock (view, midi);
                        if (done >= 0)
                            for (int i = 0; i < n; ++i)
                            {
                                const double y = std::max (std::abs (double (view.getSample (0, i))), std::abs (double (view.getSample (1, i))));
                                if (! std::isfinite (y)) { ++invalid; return 1; }
                                tail[size_t (done + i)] = float (y);
                                peak = std::max (peak, y);
                                if (done + i >= int (std::ceil (report * sr))) after = std::max (after, y);
                                if (done + i >= count - int (sr)) end = std::max (end, y);
                            }
                        done += n;
                    }
                    int last60 = -1, last120 = -1;
                    for (int i = 0; i < count; ++i)
                    {
                        if (tail[size_t (i)] > peak * 0.001) last60 = i;
                        if (tail[size_t (i)] > peak * 0.000001) last120 = i;
                    }
                    const auto relativeDb = [peak] (double v) { return 20.0 * std::log10 (std::max (1.0e-30, peak > 0 ? v / peak : 0.0)); };
                    if (! std::isfinite (report) || report < 0.0 || (c.bands == 0 && peak != 0.0)
                        || (c.bands > 0 && c.gain != 0.0 && peak == 0.0)) ++invalid;
                    std::printf ("%.0f,%s,%s,%s,%d,%d,%.9g,%.9g,%.9g,%.9g,%.9f,%.9f,%.12g,%.9f,%.9f,%.6f,%.6f,%d,%d,%.9f\n",
                                 sr, c.name, tone ? "tone" : "impulse", ragged ? "ragged" : "256", c.bands, c.shape,
                                 b.frequencyHz, b.gainDb, b.q, b.slopeDbPerOct, report, pole60, peak,
                                 double (last60 + 1) / sr, double (last120 + 1) / sr, relativeDb (after), relativeDb (end),
                                 end > peak * 0.001 ? 1 : 0, end > peak * 0.000001 ? 1 : 0, double (count) / sr);
                }
    std::fprintf (stderr, "Invalid measurement cases: %d\n", invalid);
    return invalid == 0 ? 0 : 1;
}

int changingTailProbe (int* checkCount = nullptr, int* failureCount = nullptr)
{
    const char* cases[] = { "settled", "dynamic_internal", "dynamic_external", "gain_zero",
                            "frequency_jump", "disable", "band_listen", "detector_listen" };
    if (checkCount == nullptr)
        std::puts ("sr,case,placement,callback,report_s,peak,after_report,last_60_s,end_peak");
    for (double sr : { 32000.0, 48000.0, 96000.0 })
        for (int scenario = 0; scenario < int (std::size (cases)); ++scenario)
            for (int placement = 0; placement < 3; ++placement)
                for (bool ragged : { false, true })
                {
                    RookEQProcessor p;
                    if (! applyHostLayout (p)) return 1;
                    setParam (p, "b1_on", 1.0f);
                    setParam (p, "b1_freq", 100.0f);
                    setParam (p, "b1_gain", 30.0f);
                    setParam (p, "b1_q", 40.0f);
                    setParam (p, "b1_place", float (placement));
                    setParam (p, "b1_dynon", scenario == 1 || scenario == 2 || scenario == 7 ? 1.0f : 0.0f);
                    setParam (p, "b1_dynext", scenario == 2 ? 1.0f : 0.0f);
                    setParam (p, "b1_dynthresh", -48.0f);
                    setParam (p, "b1_dynattack", 1.0f);
                    setParam (p, "b1_dynrelease", 1000.0f);
                    prepareLikeHost (p, sr, 256);
                    if (scenario == 6) p.listenBand.store (0);
                    if (scenario == 7) p.auditionBand.store (0);
                    const int warm = int (4 * sr);
                    const double initialReport = p.getTailLengthSeconds();
                    if (! std::isfinite (initialReport) || initialReport > 60.0) return 2;
                    const int count = int (std::ceil ((initialReport + 2.0) * sr));
                    std::vector<float> tail (size_t (count), 0.0f);
                    juce::AudioBuffer<float> buffer (4, 1024);
                    juce::MidiBuffer midi;
                    const int pattern[] = { 17, 511, 64, 1024, 3, 257 };
                    int callback = 0;
                    double report = initialReport, peak = 0.0, after = 0.0, end = 0.0;
                    for (int done = -warm; done < count;)
                    {
                        if (done == 0)
                        {
                            if (scenario == 3) setParam (p, "b1_gain", 0.0f);
                            if (scenario == 4) setParam (p, "b1_freq", 10000.0f);
                            if (scenario == 5) setParam (p, "b1_on", 0.0f);
                            report = p.getTailLengthSeconds();
                            if (! std::isfinite (report) || report < 0.0 || report > initialReport + 1.0) return 3;
                        }
                        int n = std::min (ragged ? pattern[callback++ % std::size (pattern)] : 256, count - done);
                        if (done < 0) n = std::min (n, -done);
                        buffer.clear();
                        if (done < 0)
                            for (int i = 0; i < n; ++i)
                            {
                                const float x = float (0.1 * std::cos (2.0 * juce::MathConstants<double>::pi
                                                                     * 100.0 * (done + i) / sr));
                                buffer.setSample (0, i, x);
                                buffer.setSample (1, i, placement == 2 ? -x : x);
                                buffer.setSample (2, i, x);
                                buffer.setSample (3, i, placement == 2 ? -x : x);
                            }
                        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 4, n);
                        p.processBlock (view, midi);
                        if (done >= 0)
                            for (int i = 0; i < n; ++i)
                            {
                                const double left = std::abs (double (view.getSample (0, i)));
                                const double right = std::abs (double (view.getSample (1, i)));
                                if (! std::isfinite (left) || ! std::isfinite (right)) return 4;
                                const double y = std::max (left, right);
                                tail[size_t (done + i)] = float (y);
                                peak = std::max (peak, y);
                                if (done + i >= int (std::ceil (report * sr))) after = std::max (after, y);
                                if (done + i >= count - int (sr)) end = std::max (end, y);
                            }
                        done += n;
                    }
                    int last60 = -1;
                    for (int i = 0; i < count; ++i)
                        if (tail[size_t (i)] > peak * 0.001) last60 = i;
                    if (peak <= 1.0e-10) return 5;
                    if (checkCount == nullptr)
                        std::printf ("%.0f,%s,%d,%s,%.9f,%.12g,%.12g,%.9f,%.12g\n", sr, cases[scenario],
                                     placement, ragged ? "ragged" : "256", report, peak, after,
                                     double (last60 + 1) / sr, end);
                    else
                    {
                        ++*checkCount;
                        if (after > peak * 0.001 || after > 1.0e-6 || end > 1.0e-6)
                        {
                            ++*failureCount;
                            std::printf ("FAIL changing tail %.0f %s placement %d: report %.9f, peak %.9g, after %.9g\n",
                                         sr, cases[scenario], placement, report, peak, after);
                        }
                    }
                }
    return 0;
}

void runComparisonChecks (int& checks, int& failures)
{
    auto expect = [&] (bool ok, const char* label)
    {
        ++checks;
        if (! ok) { ++failures; std::printf ("FAIL comparison %s\n", label); }
    };

    auto p = std::make_unique<RookEQProcessor>();
    applyHostLayout (*p);
    auto value = [&] (const char* id)
    {
        return p->state().getRawParameterValue (id)->load();
    };

    p->themeId = 3;
    p->analyzerSource = int (RookEQProcessor::AnalyzerSource::prePost);
    p->setPresetName ("Comparison Fixture");
    setParam (*p, "b1_on", 1.0f);
    setParam (*p, "b1_gain", 6.0f);
    p->selectComparisonSlot (RookEQProcessor::ComparisonSlot::b);
    expect (p->comparisonSlot() == RookEQProcessor::ComparisonSlot::b
                && value ("b1_on") == 0.0f
                && std::abs (value ("b1_gain")) < 0.01f,
            "switching to B saves A and recalls the independent default");
    expect (p->themeId.load() == 3
                && p->analyzerSource.load() == int (RookEQProcessor::AnalyzerSource::prePost)
                && p->presetName() == "Comparison Fixture",
            "comparison recall leaves appearance, analyzer and preset label unchanged");

    setParam (*p, "b1_on", 1.0f);
    setParam (*p, "b1_gain", -4.0f);
    p->selectComparisonSlot (RookEQProcessor::ComparisonSlot::a);
    expect (value ("b1_on") == 1.0f
                && std::abs (value ("b1_gain") - 6.0f) < 0.01f,
            "switching back recalls A after B was edited");

    juce::MemoryBlock saved;
    p->getStateInformation (saved);

    auto legacyXml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), int (saved.getSize()));
    juce::MemoryBlock legacyState;
    if (legacyXml != nullptr)
    {
        if (auto* comparison = legacyXml->getChildByName ("ROOKEQ_COMPARISON"))
            legacyXml->removeChildElement (comparison, true);
        juce::AudioProcessor::copyXmlToBinary (*legacyXml, legacyState);
    }
    auto legacy = std::make_unique<RookEQProcessor>();
    applyHostLayout (*legacy);
    legacy->setStateInformation (legacyState.getData(), int (legacyState.getSize()));
    setParam (*legacy, "b1_gain", 2.0f);
    legacy->selectComparisonSlot (RookEQProcessor::ComparisonSlot::b);
    expect (legacy->comparisonSlot() == RookEQProcessor::ComparisonSlot::b
                && std::abs (legacy->state().getRawParameterValue ("b1_gain")->load() - 6.0f) < 0.01f,
            "a legacy session initializes both sides from its recalled sound");

    auto recalled = std::make_unique<RookEQProcessor>();
    applyHostLayout (*recalled);
    recalled->setStateInformation (saved.getData(), int (saved.getSize()));
    auto recalledValue = [&] (const char* id)
    {
        return recalled->state().getRawParameterValue (id)->load();
    };
    expect (recalled->comparisonSlot() == RookEQProcessor::ComparisonSlot::a
                && std::abs (recalledValue ("b1_gain") - 6.0f) < 0.01f,
            "session recall restores the active side and its sound");
    recalled->selectComparisonSlot (RookEQProcessor::ComparisonSlot::b);
    expect (std::abs (recalledValue ("b1_gain") + 4.0f) < 0.01f,
            "session recall preserves the inactive side");

    recalled->copyComparisonAtoB();
    expect (recalled->comparisonSlot() == RookEQProcessor::ComparisonSlot::b
                && std::abs (recalledValue ("b1_gain") - 6.0f) < 0.01f,
            "copy A to B updates B and keeps B active");
    expect (recalled->undoDescription() == "Copy A to B" && recalled->undo()
                && std::abs (recalledValue ("b1_gain") + 4.0f) < 0.01f,
            "copy A to B is one undoable action");
    expect (recalled->redo()
                && std::abs (recalledValue ("b1_gain") - 6.0f) < 0.01f,
            "redo reapplies copy A to B");

    recalled->selectComparisonSlot (RookEQProcessor::ComparisonSlot::a);
    expect (recalled->undoDescription() == "Switch to A"
                && recalled->undo()
                && recalled->comparisonSlot() == RookEQProcessor::ComparisonSlot::b,
            "a comparison switch is one undoable action");
}
}

static void interruptedBypassChecks (int& checks, int& failures)
{
    const int before = failures;
    double worstModel = 0.0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (int capacity : { 64, 256 })
            for (bool mono : { false, true })
                for (bool ragged : { false, true })
                    for (bool emptyCallbacks : { false, true })
                        for (int scenario = 0; scenario < 3; ++scenario)
                        {
                            const bool filtered = scenario == 0;
                            const bool initiallyDry = scenario == 2;
                            auto actual = std::make_unique<RookEQProcessor>();
                            auto wet = std::make_unique<RookEQProcessor>();
                            bool valid = true;
                            for (auto* p : { actual.get(), wet.get() })
                            {
                                valid = (mono ? applyMonoLayout (*p) : applyHostLayout (*p)) && valid;
                                setParam (*p, "ingain", -6.0f);
                                setParam (*p, "outgain", -9.0f);
                                if (filtered)
                                {
                                    setParam (*p, "b1_on", 1.0f);
                                    setParam (*p, "b1_shape", float (int (rookeq::Shape::bell)));
                                    setParam (*p, "b1_freq", 120.0f);
                                    setParam (*p, "b1_gain", 18.0f);
                                    setParam (*p, "b1_q", 10.0f);
                                }
                                setParam (*p, "bypass", p == actual.get() && initiallyDry ? 1.0f : 0.0f);
                                prepareLikeHost (*p, sr, capacity);
                            }

                            const int events[] = { int (0.100 * sr),
                                int ((filtered ? 0.105 : 0.125) * sr),
                                int ((filtered ? 0.107 : 0.130) * sr),
                                int ((filtered ? 0.111 : 0.133) * sr) };
                            const int total = int (0.200 * sr);
                            const int pattern[] = { 1, 17, 511, 1024, 3, 257 };
                            const int channels = mono ? 1 : 4;
                            juce::AudioBuffer<float> input (channels, 1024), output (channels, 1024),
                                                     control (channels, 1024);
                            juce::MidiBuffer midi;
                            int done = 0, blockIndex = 0, nextEvent = 0, segmentStart = 0;
                            bool targetDry = initiallyDry;
                            double mixAtStart = initiallyDry ? 1.0 : 0.0;
                            double modelError = 0.0, sidechainError = 0.0, contrast = 0.0, filterEffect = 0.0;
                            auto mixAt = [&] (int sample)
                            {
                                return std::clamp (mixAtStart + (targetDry ? 1.0 : -1.0)
                                    * double (sample - segmentStart) / (0.015 * sr), 0.0, 1.0);
                            };
                            while (done < total)
                            {
                                if (nextEvent < 4 && done == events[nextEvent])
                                {
                                    mixAtStart = mixAt (done);
                                    segmentStart = done;
                                    targetDry = ! targetDry;
                                    setParam (*actual, "bypass", targetDry ? 1.0f : 0.0f);
                                    ++nextEvent;
                                }
                                int n = ragged ? pattern[blockIndex++ % 6] : 32;
                                n = std::min (n, total - done);
                                if (nextEvent < 4) n = std::min (n, events[nextEvent] - done);
                                for (int i = 0; i < n; ++i)
                                {
                                    const double t = double (done + i) / sr;
                                    const double phase = 2.0 * juce::MathConstants<double>::pi * t;
                                    input.setSample (0, i, float (0.13 * std::sin (120.0 * phase)
                                                                 + 0.07 * std::sin (997.0 * phase)));
                                    if (! mono)
                                    {
                                        input.setSample (1, i, float (0.08 * std::cos (83.0 * phase)
                                                                     - 0.11 * std::sin (1759.0 * phase)));
                                        input.setSample (2, i, float (0.19 * std::sin (631.0 * phase)));
                                        input.setSample (3, i, float (-0.23 * std::cos (277.0 * phase)));
                                    }
                                }
                                for (int ch = 0; ch < channels; ++ch)
                                {
                                    output.copyFrom (ch, 0, input, ch, 0, n);
                                    control.copyFrom (ch, 0, input, ch, 0, n);
                                }
                                if (emptyCallbacks)
                                {
                                    juce::AudioBuffer<float> empty (output.getArrayOfWritePointers(), channels, 0);
                                    actual->processBlock (empty, midi);
                                    actual->processBlock (empty, midi);
                                }
                                juce::AudioBuffer<float> subject (output.getArrayOfWritePointers(), channels, n);
                                juce::AudioBuffer<float> reference (control.getArrayOfWritePointers(), channels, n);
                                actual->processBlock (subject, midi);
                                wet->processBlock (reference, midi);
                                for (int i = 0; i < n; ++i)
                                {
                                    const double mix = mixAt (done + i + 1);
                                    for (int ch = 0; ch < (mono ? 1 : 2); ++ch)
                                    {
                                        const double dry = input.getSample (ch, i);
                                        const double processed = control.getSample (ch, i);
                                        const double got = output.getSample (ch, i);
                                        valid = valid && std::isfinite (got) && std::isfinite (processed);
                                        const double expected = processed * (1.0 - mix) + dry * mix;
                                        modelError = worseOf (modelError, std::abs (got - expected));
                                        if (done + i >= events[0])
                                        {
                                            contrast = worseOf (contrast, std::abs (processed - dry));
                                            filterEffect = worseOf (filterEffect, std::abs (processed
                                                - dry * std::pow (10.0, -15.0 / 20.0)));
                                        }
                                    }
                                    for (int ch = 2; ch < channels; ++ch)
                                        sidechainError = worseOf (sidechainError,
                                            std::abs (double (output.getSample (ch, i)) - input.getSample (ch, i)));
                                }
                                done += n;
                            }
                            auto expect = [&] (bool ok, const char* label, double value)
                            {
                                ++checks;
                                if (! ok)
                                {
                                    ++failures;
                                    std::printf ("FAIL: interrupted bypass %s: scenario=%d sr=%.0f prepared=%d "
                                                 "%s %s empty=%d (%.9g)\n", label, scenario, sr, capacity,
                                                 mono ? "mono" : "stereo", ragged ? "ragged" : "32",
                                                 int (emptyCallbacks), value);
                                }
                            };
                            expect (valid && nextEvent == 4, "finite complete render", modelError);
                            expect (std::isfinite (contrast) && contrast > 0.05
                                    && (! filtered || (std::isfinite (filterEffect) && filterEffect > 0.01)),
                                    "wet/dry and resonant positive controls", contrast);
                            expect (std::isfinite (modelError) && modelError < 2.0e-5,
                                    "continuous 15 ms fade and preserved filter state", modelError);
                            if (! mono)
                                expect (sidechainError == 0.0, "sidechain samples unchanged", sidechainError);
                            worstModel = worseOf (worstModel, modelError);
                        }
    std::printf ("%s: interrupted bypass sample model, worst error %.9g\n",
                 failures == before ? "PASS" : "FAIL", worstModel);
}

int main (int argc, char** argv)
{
    const bool runOversized = ! (argc > 1 && juce::String (argv[1]) == "--no-oversized");

    std::setvbuf (stdout, nullptr, _IONBF, 0);

    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc == 2 && juce::String (argv[1]) == "--trim-timing-probe")
        return trimTimingProbe();
    if (argc == 2 && juce::String (argv[1]) == "--tail-probe")
        return renderedTailProbe();
    if (argc == 2 && juce::String (argv[1]) == "--changing-tail-probe")
        return changingTailProbe();
    if (argc == 2 && juce::String (argv[1]) == "--bypass-transition-checks")
    {
        int checks = 0, failures = 0;
        interruptedBypassChecks (checks, failures);
        std::printf ("%d checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    if (argc == 2 && juce::String (argv[1]) == "--audition-source-checks")
    {
        int checks = 0, failures = 0;
        auditionSourceChecks (checks, failures);
        std::printf ("%d checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    RookEQProcessor processor;

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    if (! processor.setBusesLayout (layout))
    {
        std::printf ("FAIL: host could not enable the stereo sidechain bus\n");
        return 1;
    }

    const int prepared = 256;
    prepareLikeHost (processor, 48000.0, prepared);

    setParam (processor, "b1_on", 1.0f);
    setParam (processor, "b1_shape", float (int (rookeq::Shape::bell)));
    setParam (processor, "b1_freq", 1000.0f);
    setParam (processor, "b1_gain", 0.0f);
    setParam (processor, "b1_q", 1.0f);
    setParam (processor, "b1_dynon", 1.0f);
    setParam (processor, "b1_dynext", 1.0f);
    setParam (processor, "b1_dynthresh", -26.0f);
    setParam (processor, "b1_dynknee", 0.0f);
    setParam (processor, "b1_dynattack", 1.0f);
    setParam (processor, "b1_dynrelease", 10.0f);
    setParam (processor, "outgain", 0.0f);
    processor.auditionBand.store (0);

    std::printf ("buses: total in %d, main in %d, sidechain in %d, out %d\n",
                 processor.getTotalNumInputChannels(),
                 processor.getChannelCountOfBus (true, 0),
                 processor.getChannelCountOfBus (true, 1),
                 processor.getTotalNumOutputChannels());

    int failures = 0;
    int checks = 0;

    {
        RookEQProcessor tapProcessor;
        applyHostLayout (tapProcessor);
        setParam (tapProcessor, "ingain", -6.0f);
        setParam (tapProcessor, "outgain", 6.0f);
        prepareLikeHost (tapProcessor, 48000.0, prepared);

        juce::AudioBuffer<float> block (4, prepared);
        block.clear();
        for (int i = 0; i < prepared; ++i)
        {
            block.setSample (0, i, 0.25f);
            block.setSample (1, i, -0.125f);
            block.setSample (2, i, 0.5f);
            block.setSample (3, i, -0.25f);
        }
        juce::MidiBuffer midi;
        tapProcessor.processBlock (block, midi);

        std::vector<float> left (prepared), right (prepared);
        auto expectTap = [&] (rookeq::SpectrumTap& tap, float wantLeft, float wantRight,
                              const char* name)
        {
            ++checks;
            if (! tap.readLatest (left.data(), right.data(), prepared)
                || std::abs (left.back() - wantLeft) > 1.0e-6f
                || std::abs (right.back() - wantRight) > 1.0e-6f)
            {
                std::printf ("FAIL: %s tap got %.7f / %.7f, want %.7f / %.7f\n",
                             name, left.back(), right.back(), wantLeft, wantRight);
                ++failures;
            }
        };

        const float inputScale = juce::Decibels::decibelsToGain (-6.0f);
        const float outputScale = juce::Decibels::decibelsToGain (6.0f);
        expectTap (tapProcessor.preAnalyzerTap(), 0.25f * inputScale,
                   -0.125f * inputScale, "pre");
        expectTap (tapProcessor.postAnalyzerTap(), 0.25f * inputScale * outputScale,
                   -0.125f * inputScale * outputScale, "post");
        expectTap (tapProcessor.sidechainAnalyzerTap(), 0.5f, -0.25f, "sidechain");
        ++checks;
        if (! tapProcessor.sidechainAnalyzerAvailable())
        {
            std::printf ("FAIL: enabled sidechain tap reports unavailable\n");
            ++failures;
        }
        ++checks;
        const float sidechainPeak = juce::jmax (tapProcessor.sidechainLevels().drain (0),
                                                tapProcessor.sidechainLevels().drain (1));
        if (std::abs (sidechainPeak - 0.5f) > 1.0e-6f)
        {
            std::printf ("FAIL: sidechain status peak got %.7f, want 0.5000000\n", sidechainPeak);
            ++failures;
        }
    }

    const float at0   = auditionPeakAtTrim (processor, 0.0f,   prepared, prepared);
    const float atM12 = auditionPeakAtTrim (processor, -12.0f, prepared, prepared);
    const float deltaDb = juce::Decibels::gainToDecibels (juce::jmax (1.0e-12f, atM12))
                        - juce::Decibels::gainToDecibels (juce::jmax (1.0e-12f, at0));

    std::printf ("sidechain audition peak  trim   0 dB: %.6f (%.4f dBFS)\n",
                 at0, juce::Decibels::gainToDecibels (juce::jmax (1.0e-12f, at0)));
    std::printf ("sidechain audition peak  trim -12 dB: %.6f (%.4f dBFS)\n",
                 atM12, juce::Decibels::gainToDecibels (juce::jmax (1.0e-12f, atM12)));
    std::printf ("delta: %.4f dB (expected 0.0000)\n", deltaDb);

    ++checks;
    if (at0 < 1.0e-4f)
    {
        std::printf ("FAIL: audition output is silent - the probe is not measuring anything\n");
        ++failures;
    }

    ++checks;
    if (std::abs (deltaDb) > 0.01f)
    {
        std::printf ("FAIL: the input trim moved the external sidechain by %.4f dB\n", deltaDb);
        ++failures;
    }
    else
    {
        std::printf ("PASS: external sidechain is independent of the input trim\n");
    }

    if (! runOversized)
    {
        std::printf ("%s (oversized section skipped)\n",
                     failures == 0 ? "ALL CHECKS PASS" : "CHECKS FAILED");
        return failures == 0 ? 0 : 1;
    }

    setParam (processor, "ingain", 0.0f);

    struct Case { int hostBlock; bool withAudition; };
    for (const Case& c : { Case { prepared * 2, false }, Case { prepared * 2, true },
                           Case { 300,          false }, Case { 300,          true } })
    {
        const bool withAudition = c.withAudition;
        char label[64];
        std::snprintf (label, sizeof (label), "%d into %d, audition %s",
                       c.hostBlock, prepared, withAudition ? "on" : "off");
        const char* what = label;
        const auto ref = renderSpan (prepared, splitLengths (prepared, c.hostBlock), withAudition);
        const auto got = renderSpan (prepared, callbackLengths (c.hostBlock), withAudition);

        if (ref.empty() || ref.size() != got.size())
        {
            std::printf ("FAIL: %s: span sizes differ (%d vs %d) - nothing was compared\n",
                         what, int (ref.size()), int (got.size()));
            ++failures;
            continue;
        }

        ++checks;
        const float refPeak = spanPeak (ref);
        if (refPeak < (withAudition ? 1.0e-4f : 1.0e-9f))
        {
            std::printf ("FAIL: %s: the un-split reference is silent (peak %.9f)"
                         " - nothing to compare against\n", what, refPeak);
            ++failures;
        }

        ++checks;
        int differing = 0;
        double worst = 0.0;
        int worstAt = -1;
        for (size_t i = 0; i < ref.size(); ++i)
        {
            if (! std::isfinite (got[i]))
            {
                differing = int (ref.size());
                worst = std::numeric_limits<double>::infinity();
                worstAt = int (i);
                break;
            }
            const double d = std::abs (double (got[i]) - double (ref[i]));
            if (d != 0.0)
            {
                ++differing;
                if (d > worst) { worst = d; worstAt = int (i); }
            }
        }

        std::printf ("oversized block (%s): reference peak %.6f, %d of %d samples differ",
                     what, refPeak, differing, int (ref.size()));
        if (differing != 0)
            std::printf (", worst %.9g at index %d", worst, worstAt);
        std::printf ("\n");

        if (differing != 0)
        {
            std::printf ("FAIL: %s: splitting the callback changed the output\n", what);
            ++failures;
        }
        else
        {
            std::printf ("PASS: %s: every sample identical to the un-split chunk sequence\n", what);
        }
    }

    for (const bool withAudition : { false, true })
    {
        const char* what = withAudition ? "ragged + automation, audition on"
                                        : "ragged + automation, audition off";
        const auto ref = renderAutomated (prepared, raggedLengths (prepared, true),  withAudition);
        const auto got = renderAutomated (prepared, raggedLengths (prepared, false), withAudition);

        ++checks;
        const float refPeak = spanPeak (ref);
        if (ref.empty() || ref.size() != got.size() || refPeak < 1.0e-3f)
        {
            std::printf ("FAIL: %s: nothing to compare (sizes %d vs %d, reference peak %.9f)\n",
                         what, int (ref.size()), int (got.size()), refPeak);
            ++failures;
            continue;
        }

        ++checks;
        int differing = 0;
        size_t firstAt = 0;
        for (size_t i = 0; i < ref.size(); ++i)
            if (! (got[i] == ref[i]))
                if (differing++ == 0) firstAt = i;

        std::printf ("oversized block (%s): reference peak %.6f, %d of %d samples differ",
                     what, refPeak, differing, int (ref.size()));
        if (differing != 0)
            std::printf (", first at sample %d", int (firstAt / 2));
        std::printf ("\n");

        if (differing != 0)
        {
            std::printf ("FAIL: %s: splitting the callback changed the output\n", what);
            ++failures;
        }
        else
        {
            std::printf ("PASS: %s: every sample identical to the un-split chunk sequence\n", what);
        }
    }

    {
        RookEQProcessor p;
        if (! applyHostLayout (p))
        {
            std::printf ("FAIL: diagnostics check could not apply the host layout\n");
            ++failures;
        }
        else
        {
            prepareLikeHost (p, 48000.0, prepared);
            configureDynamicBell (p);

            const int callbacks = 3;
            const int hostBlock = prepared * 4;
            juce::AudioBuffer<float> buf (4, hostBlock);
            juce::MidiBuffer midi;
            double phase = 0.0;
            for (int i = 0; i < callbacks; ++i)
            {
                buf.clear();
                fill (buf, hostBlock, phase, 48000.0, 0.001f, 0.5f);
                p.processBlock (buf, midi);
            }

            const auto& d = p.diagnostics();
            std::printf ("diagnostics after %d callbacks of %d (prepared %d):"
                         " blocks=%lld, blockLen=%d..%d, sr=%.1f, bypassBlocks=%lld\n",
                         callbacks, hostBlock, prepared,
                         d.blockCount(), d.smallestBlock(), d.largestBlock(),
                         d.sampleRate(), d.bypassedCount());

            ++checks;
            if (d.blockCount() != callbacks)
            {
                std::printf ("FAIL: %lld blocks recorded for %d host callbacks\n",
                             d.blockCount(), callbacks);
                ++failures;
            }

            ++checks;
            if (d.largestBlock() != hostBlock || d.smallestBlock() != hostBlock)
            {
                std::printf ("FAIL: blockLen recorded %d..%d, host delivered %d every time\n",
                             d.smallestBlock(), d.largestBlock(), hostBlock);
                ++failures;
            }

            ++checks;
            if (! juce::approximatelyEqual (d.sampleRate(), 48000.0))
            {
                std::printf ("FAIL: sample rate recorded %.1f, prepared at 48000\n",
                             d.sampleRate());
                ++failures;
            }

            ++checks;
            if (d.bypassedCount() != 0)
            {
                std::printf ("FAIL: %lld bypassed blocks recorded, bypass was never on\n",
                             d.bypassedCount());
                ++failures;
            }

            ++checks;
            if (d.largestChunk() > prepared || d.chunkOverrunCount() != 0)
            {
                std::printf ("FAIL: a chunk of %d reached the signal path, prepared for %d"
                             " (%lld breaches counted)\n",
                             d.largestChunk(), prepared, d.chunkOverrunCount());
                ++failures;
            }

            setParam (p, "bypass", 1.0f);
            buf.clear();
            fill (buf, hostBlock, phase, 48000.0, 0.001f, 0.5f);
            p.processBlock (buf, midi);

            ++checks;
            if (d.bypassedCount() != 1 || d.blockCount() != callbacks + 1)
            {
                std::printf ("FAIL: after one bypassed callback: blocks=%lld (want %d),"
                             " bypassBlocks=%lld (want 1)\n",
                             d.blockCount(), callbacks + 1, d.bypassedCount());
                ++failures;
            }
            else
            {
                std::printf ("PASS: one record per host callback, at the host's size,"
                             " with the real sample rate and bypass state\n");
            }
        }

        RookEQProcessor p2;
        if (! applyHostLayout (p2))
        {
            std::printf ("FAIL: second-rate diagnostics check could not apply the host layout\n");
            ++failures;
        }
        else
        {
            const int before = failures;

            const double sr2 = 96000.0;
            const int prepared2 = 128;
            const int hostBlock2 = 480;
            prepareLikeHost (p2, sr2, prepared2);
            configureDynamicBell (p2);

            juce::AudioBuffer<float> buf2 (4, hostBlock2);
            juce::MidiBuffer midi2;
            double phase2 = 0.0;
            buf2.clear();
            fill (buf2, hostBlock2, phase2, sr2, 0.001f, 0.5f);
            p2.processBlock (buf2, midi2);

            const auto& d2 = p2.diagnostics();
            std::printf ("second instance: sr=%.1f, blocks=%lld, blockLen=%d..%d,"
                         " largestChunk=%d (prepared %d)\n",
                         d2.sampleRate(), d2.blockCount(), d2.smallestBlock(),
                         d2.largestBlock(), d2.largestChunk(), prepared2);

            ++checks;
            if (! juce::approximatelyEqual (d2.sampleRate(), sr2))
            {
                std::printf ("FAIL: sample rate recorded %.1f at a %.0f Hz instance\n",
                             d2.sampleRate(), sr2);
                ++failures;
            }

            ++checks;
            if (d2.largestBlock() != hostBlock2 || d2.blockCount() != 1)
            {
                std::printf ("FAIL: one callback of %d recorded as blocks=%lld, blockLen up to %d\n",
                             hostBlock2, d2.blockCount(), d2.largestBlock());
                ++failures;
            }

            ++checks;
            if (d2.largestChunk() > prepared2 || d2.chunkOverrunCount() != 0)
            {
                std::printf ("FAIL: a chunk of %d reached the signal path, prepared for %d"
                             " (%lld breaches counted)\n",
                             d2.largestChunk(), prepared2, d2.chunkOverrunCount());
                ++failures;
            }

            const int hostBlock3 = 200;
            buf2.setSize (4, hostBlock3, false, true, true);
            buf2.clear();
            fill (buf2, hostBlock3, phase2, sr2, 0.001f, 0.5f);
            p2.processBlock (buf2, midi2);

            ++checks;
            if (d2.smallestBlock() != hostBlock3 || d2.largestBlock() != hostBlock2)
            {
                std::printf ("FAIL: after callbacks of %d then %d, blockLen reads %d..%d\n",
                             hostBlock2, hostBlock3, d2.smallestBlock(), d2.largestBlock());
                ++failures;
            }

            const double sr3 = 44100.0;
            prepareLikeHost (p2, sr3, prepared2);
            buf2.clear();
            fill (buf2, hostBlock3, phase2, sr3, 0.001f, 0.5f);
            p2.processBlock (buf2, midi2);

            ++checks;
            if (! juce::approximatelyEqual (d2.sampleRate(), sr3))
            {
                std::printf ("FAIL: re-prepared at %.0f Hz, still recording %.1f\n",
                             sr3, d2.sampleRate());
                ++failures;
            }

            ++checks;
            if (d2.chunkCapSeen() != prepared2)
            {
                std::printf ("FAIL: processChunk passed a cap of %d, prepared for %d"
                             " - the breach check is disabled\n",
                             d2.chunkCapSeen(), prepared2);
                ++failures;
            }

            if (failures == before)
                std::printf ("PASS: rate, block length and the cap are re-recorded when they"
                             " change, and no chunk exceeded the prepared size\n");
        }
    }

    diagnosticsChecks (checks, failures);

    {
        rookeq::Diagnostics probe;

        probe.noteChunk (300, 256);
        ++checks;
        if (probe.chunkOverrunCount() != 1)
        {
            std::printf ("FAIL: a 300-sample chunk against a cap of 256 counted %lld breaches\n",
                         probe.chunkOverrunCount());
            ++failures;
        }

        probe.noteChunk (257, 256);
        ++checks;
        if (probe.chunkOverrunCount() != 2)
        {
            std::printf ("FAIL: a chunk one sample over the cap counted %lld breaches, want 2\n",
                         probe.chunkOverrunCount());
            ++failures;
        }

        probe.noteChunk (256, 256);
        ++checks;
        if (probe.chunkOverrunCount() != 2)
        {
            std::printf ("FAIL: a chunk exactly at the cap counted as a breach: %lld\n",
                         probe.chunkOverrunCount());
            ++failures;
        }

        // A zero cap disables the limit.
        probe.noteChunk (300, 0);
        ++checks;
        if (probe.chunkOverrunCount() != 2)
        {
            std::printf ("FAIL: an exempt chunk (cap 0) counted as a breach: %lld\n",
                         probe.chunkOverrunCount());
            ++failures;
        }
        else
        {
            std::printf ("PASS: the breach counter counts breaches and exempts cap 0\n");
        }
    }

    {
        RookEQProcessor fresh;
        juce::MemoryBlock bare;
        fresh.getStateInformation (bare);

        auto xml = juce::AudioProcessor::getXmlFromBinary (bare.getData(), int (bare.getSize()));

        {
            auto writer = std::make_unique<RookEQProcessor>();
            writer->setPresetName ("Round Trip");
            juce::MemoryBlock named;
            writer->getStateInformation (named);
            writer.reset();

            auto reader = std::make_unique<RookEQProcessor>();
            reader->setStateInformation (named.getData(), int (named.getSize()));
            ++checks;
            if (reader->presetName() != "Round Trip")
            {
                std::printf ("FAIL: presetName round trip got \"%s\", want \"Round Trip\"\n",
                             reader->presetName().toRawUTF8());
                ++failures;
            }
        }
        if (xml == nullptr)
        {
            std::printf ("FAIL: could not read a freshly saved state back\n");
            ++failures;
        }
        else
        {
            for (const char* name : { "editorWidth", "editorHeight", "editorView",
                                      "editorManualRange", "themeId", "analyzerOn",
                                      "analyzerBlock", "analyzerSmooth", "analyzerSpeed",
                                      "analyzerHold", "analyzerHoldTime", "analyzerSource",
                                      "presetName", "presetReference" })
                xml->removeAttribute (name);

            juce::MemoryBlock legacy;
            juce::AudioProcessor::copyXmlToBinary (*xml, legacy);

            RookEQProcessor dirty;
            dirty.analyzerOn = 0;      dirty.analyzerBlock = 3;
            dirty.analyzerSmooth = 2;  dirty.analyzerSpeed = 2;
            dirty.analyzerHold = 1;    dirty.analyzerHoldTime = 3;
            dirty.analyzerSource = int (RookEQProcessor::AnalyzerSource::sidechain);
            dirty.editorWidth = 1400;
            dirty.editorHeight = 900;  dirty.editorView = 1;
            dirty.editorRangeStep = 2;  dirty.themeId = 1;
            dirty.setPresetName ("Leftover");

            dirty.setStateInformation (legacy.getData(), int (legacy.getSize()));

            struct Field { const char* name; int got; int want; };
            const Field fields[] = {
                { "analyzerOn",       dirty.analyzerOn.load(),       RookEQProcessor::Defaults::analyzerOn },
                { "analyzerBlock",    dirty.analyzerBlock.load(),    RookEQProcessor::Defaults::analyzerBlock },
                { "analyzerSmooth",   dirty.analyzerSmooth.load(),   RookEQProcessor::Defaults::analyzerSmooth },
                { "analyzerSpeed",    dirty.analyzerSpeed.load(),    RookEQProcessor::Defaults::analyzerSpeed },
                { "analyzerHold",     dirty.analyzerHold.load(),     RookEQProcessor::Defaults::analyzerHold },
                { "analyzerHoldTime", dirty.analyzerHoldTime.load(), RookEQProcessor::Defaults::analyzerHoldTime },
                { "analyzerSource",   dirty.analyzerSource.load(),   RookEQProcessor::Defaults::analyzerSource },
                { "editorWidth",      dirty.editorWidth.load(),      RookEQProcessor::Defaults::editorWidth },
                { "editorHeight",     dirty.editorHeight.load(),     RookEQProcessor::Defaults::editorHeight },
                { "editorView",       dirty.editorView.load(),       RookEQProcessor::Defaults::editorView },
                { "editorRangeStep",  dirty.editorRangeStep.load(),  RookEQProcessor::Defaults::editorRangeStep },
                { "themeId",          dirty.themeId.load(),          RookEQProcessor::Defaults::themeId },
            };

            int stale = 0;
            for (const auto& f : fields)
            {
                ++checks;
                if (f.got != f.want)
                {
                    std::printf ("  STALE %-16s got %d, default %d\n", f.name, f.got, f.want);
                    ++stale;
                }
            }

            ++checks;
            if (dirty.stateReloads.load() != 1)
            {
                std::printf ("FAIL: stateReloads %d after one completed load, want 1\n",
                             dirty.stateReloads.load());
                ++failures;
            }
            const char garbage[] = "not a state";
            dirty.setStateInformation (garbage, int (sizeof (garbage)));
            ++checks;
            if (dirty.stateReloads.load() != 1)
            {
                std::printf ("FAIL: stateReloads %d after a rejected blob, want still 1\n",
                             dirty.stateReloads.load());
                ++failures;
            }

            ++checks;
            if (dirty.presetName().isNotEmpty())
            {
                std::printf ("  STALE %-16s got \"%s\", default empty\n",
                             "presetName", dirty.presetName().toRawUTF8());
                ++stale;
            }

            std::printf ("stale editor properties after loading defaults: %d of %d\n",
                         stale, int (std::size (fields)) + 1);
            if (stale != 0)
            {
                std::printf ("FAIL: %d propert%s leaked the previous load's value\n",
                             stale, stale == 1 ? "y" : "ies");
                ++failures;
            }
            else
            {
                std::printf ("PASS: every state property fell back to its own default\n");
            }
        }
    }

    {
        RookEQProcessor probe;
        if (! applyHostLayout (probe))
        {
            std::printf ("FAIL: non-finite check could not apply the host layout\n");
            ++failures;
        }
        else
        {
            const int block = 256;
            prepareLikeHost (probe, 48000.0, block);
            setParam (probe, "b1_on", 1.0f);
            setParam (probe, "b1_shape", float (int (rookeq::Shape::bell)));
            setParam (probe, "b1_freq", 1000.0f);
            setParam (probe, "b1_gain", 6.0f);
            setParam (probe, "b1_q", 1.0f);

            juce::AudioBuffer<float> buf (4, block);
            juce::MidiBuffer midi;
            int nonFinite = 0;

            // Follow one invalid input with clean blocks to detect a latched NaN.
            for (int pass = 0; pass < 8; ++pass)
            {
                buf.clear();
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        buf.setSample (ch, i, 0.25f * std::sin (float (i) * 0.05f));

                if (pass == 0)
                {
                    buf.setSample (0, 10, std::numeric_limits<float>::quiet_NaN());
                    buf.setSample (1, 11, std::numeric_limits<float>::infinity());
                }

                probe.processBlock (buf, midi);

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        if (! std::isfinite (buf.getSample (ch, i)))
                            ++nonFinite;
            }

            ++checks;
            if (nonFinite != 0)
            {
                std::printf ("FAIL: %d non-finite output sample(s) left the plugin\n", nonFinite);
                ++failures;
            }
            else
            {
                std::printf ("PASS: a NaN and an infinity in, nothing non-finite out\n");
            }
        }
    }

    {
        const int before = failures;
        auto dynBell = [] (RookEQProcessor& p, double freq)
        {
            setParam (p, "b1_on", 1.0f);
            setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
            setParam (p, "b1_freq", 8000.0f);
            setParam (p, "b1_gain", -12.0f);
            setParam (p, "b1_q", 2.0f);
            setParam (p, "b1_dynon", 1.0f);
            setParam (p, "b1_dynext", 0.0f);
            setParam (p, "b1_dynthresh", -30.0f);
            setParam (p, "b1_dynattack", 5.0f);
            setParam (p, "b1_dynrelease", 50.0f);
            juce::ignoreUnused (freq);
        };

        auto offsetAt = [&] (double toneHz)
        {
            RookEQProcessor p;
            applyHostLayout (p);
            dynBell (p, toneHz);
            prepareLikeHost (p, 48000.0, 256);
            juce::AudioBuffer<float> buf (4, 256);
            juce::MidiBuffer midi;
            double phase = 0.0;
            for (int done = 0; done < 24000; done += 256)
            {
                buf.clear();
                for (int i = 0; i < 256; ++i)
                {
                    const float v = 0.5f * float (std::sin (phase));
                    phase += 2.0 * juce::MathConstants<double>::pi * toneHz / 48000.0;
                    buf.getWritePointer (0)[i] = v;
                    buf.getWritePointer (1)[i] = v;
                }
                p.processBlock (buf, midi);
            }
            return double (p.liveDynamicOffsetDb (0));
        };

        const double inBand = offsetAt (8000.0);
        const double outOfBand = offsetAt (60.0);
        std::printf ("dynamic bell at 8 kHz: 8 kHz tone moves it %.2f dB, 60 Hz tone %.2f dB\n",
                     inBand, outOfBand);
        ++checks;
        if (inBand > -3.0)
        {
            std::printf ("FAIL: a tone inside the band barely moved it\n");
            ++failures;
        }
        ++checks;
        if (std::abs (outOfBand) > 0.5)
        {
            std::printf ("FAIL: a 60 Hz tone moved an 8 kHz band by %.2f dB - broadband detector\n",
                         outOfBand);
            ++failures;
        }
        if (failures == before)
            std::printf ("PASS: the dynamics detector hears the band's own region\n");
    }

    {
        const int before = failures;
        auto samplesTo6dB = [&] (float attackMs)
        {
            RookEQProcessor p;
            applyHostLayout (p);
            setParam (p, "b1_on", 1.0f);
            setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
            setParam (p, "b1_freq", 1000.0f);
            setParam (p, "b1_gain", -18.0f);
            setParam (p, "b1_q", 1.0f);
            setParam (p, "b1_dynon", 1.0f);
            setParam (p, "b1_dynext", 0.0f);
            setParam (p, "b1_dynthresh", -40.0f);
            setParam (p, "b1_dynattack", attackMs);
            setParam (p, "b1_dynrelease", 200.0f);
            prepareLikeHost (p, 48000.0, 32);

            juce::AudioBuffer<float> buf (4, 32);
            juce::MidiBuffer midi;
            double phase = 0.0;
            for (int done = 0; done < 48000; done += 32)
            {
                buf.clear();
                for (int i = 0; i < 32; ++i)
                {
                    const float v = 0.7f * float (std::sin (phase));
                    phase += 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
                    buf.getWritePointer (0)[i] = v;
                    buf.getWritePointer (1)[i] = v;
                }
                p.processBlock (buf, midi);
                float peak = 0.0f;
                for (int i = 0; i < 32; ++i)
                    peak = juce::jmax (peak, std::abs (buf.getReadPointer (0)[i]));
                if (peak > 0.02f && peak <= 0.7f * 0.5012f)
                    return done + 32;
            }
            return 48000;
        };

        const int fast = samplesTo6dB (1.0f);
        const int slow = samplesTo6dB (100.0f);
        std::printf ("dyn attack to -6 dB: 1 ms in %d samples, 100 ms in %d samples\n", fast, slow);
        ++checks;
        if (fast > 480)
        {
            std::printf ("FAIL: a 1 ms attack took %d samples (%.1f ms) to reach -6 dB\n",
                         fast, double (fast) / 48.0);
            ++failures;
        }
        ++checks;
        if (slow < fast * 4)
        {
            std::printf ("FAIL: 1 ms and 100 ms attacks are indistinguishable (%d vs %d samples)\n",
                         fast, slow);
            ++failures;
        }
        if (failures == before)
            std::printf ("PASS: the attack parameter, not the coefficient slew, sets the attack\n");
    }

    {
        const int before = failures;
        for (int theme = 0; theme < rookeq::kNumThemes; ++theme)
        {
            RookEQProcessor p;
            applyHostLayout (p);
            prepareLikeHost (p, 48000.0, 256);
            p.themeId = theme;

            std::unique_ptr<juce::AudioProcessorEditor> ed (RookEQEditorTestAccess::createEditor (p));
            ++checks;
            if (ed == nullptr)
            {
                std::printf ("FAIL: createEditor returned nothing for theme %d\n", theme);
                ++failures;
                continue;
            }
            ++checks;
            if (ed->getWidth() < 900 || ed->getHeight() < 500)
            {
                std::printf ("FAIL: editor opened at %dx%d for theme %d\n",
                             ed->getWidth(), ed->getHeight(), theme);
                ++failures;
            }
        }

        {
            RookEQProcessor p;
            applyHostLayout (p);
            prepareLikeHost (p, 48000.0, 256);
            {
                std::unique_ptr<juce::AudioProcessorEditor> ed (RookEQEditorTestAccess::createEditor (p));
                p.listenBand.store (0);
                p.auditionBand.store (0);
            }
            ++checks;
            if (p.listenBand.load() != -1 || p.auditionBand.load() != -1)
            {
                std::printf ("FAIL: closing the editor left listen=%d audition=%d\n",
                             p.listenBand.load(), p.auditionBand.load());
                ++failures;
            }
        }

        if (failures == before)
            std::printf ("PASS: the editor builds in every theme and releases listen when it closes\n");
    }

    {
        const int before = failures;
        RookEQProcessor saver;
        saver.editorWidth = 1234;
        saver.editorHeight = 789;
        saver.editorView = 2;
        saver.editorRangeStep = 3;
        saver.themeId = 3;
        saver.setPresetName ("Round Trip");

        juce::MemoryBlock blob;
        saver.getStateInformation (blob);

        RookEQProcessor loader;
        loader.setStateInformation (blob.getData(), int (blob.getSize()));

        struct Field { const char* name; int got, want; };
        for (const Field& f : { Field { "editorWidth", loader.editorWidth.load(), 1234 },
                                Field { "editorHeight", loader.editorHeight.load(), 789 },
                                Field { "editorView", loader.editorView.load(), 2 },
                                Field { "editorRangeStep", loader.editorRangeStep.load(), 3 },
                                Field { "themeId", loader.themeId.load(), 3 } })
        {
            ++checks;
            if (f.got != f.want)
            {
                std::printf ("FAIL: %s round trip got %d, want %d\n", f.name, f.got, f.want);
                ++failures;
            }
        }

        {
            auto tree = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (
                blob.getData(), int (blob.getSize())));
            tree.removeProperty ("themeName", nullptr);
            tree.setProperty ("themeId", 2, nullptr);
            juce::MemoryBlock legacy;
            {
                juce::MemoryOutputStream out (legacy, false);
                auto xml = tree.createXml();
                juce::AudioProcessor::copyXmlToBinary (*xml, legacy);
            }
            RookEQProcessor old;
            old.setStateInformation (legacy.getData(), int (legacy.getSize()));
            ++checks;
            if (old.themeId.load() != 0)
            {
                std::printf ("FAIL: a legacy themeId reloaded as %d, want the default 0\n",
                             old.themeId.load());
                ++failures;
            }
        }

        if (failures == before)
            std::printf ("PASS: editor state round trips by value, and a legacy theme id defaults\n");
    }

    {
        const int before = failures;
        const int total = 48000;
        const size_t tail = 24000;
        const double srcDb = 20.0 * std::log10 (0.5 / std::sqrt (2.0));
        const double qLis = 1.4 * rookeq::design::qConventionScale;
        const double k = 1.0 / (2.0 * qLis), rr = std::sqrt (1.0 + k * k);

        auto bell = [] (RookEQProcessor& p)
        {
            setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
            setParam (p, "b1_freq", 1000.0f);
            setParam (p, "b1_gain", 0.0f);
            setParam (p, "b1_q", 1.4f);
        };
        auto bellCut = [] (RookEQProcessor& p)
        {
            setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
            setParam (p, "b1_freq", 1000.0f);
            setParam (p, "b1_gain", -12.0f);
            setParam (p, "b1_q", 1.4f);
        };
        {
            const auto run = renderListen (bellCut, 1000.0, total, 0, -1);
            const double got = rmsDb (run.l, tail) - srcDb;
            std::printf ("listen bell centre with a -12 dB cut: %.3f dB\n", got);
            ++checks;
            if (std::abs (got + 12.0) > 0.1) { std::printf ("FAIL: listen does not hear the band's -12 dB\n"); ++failures; }
        }

        struct Probe { const char* what; double f, wantDb, tol; bool below; };
        for (const Probe& pr : { Probe { "bell centre (0 dB, flat band)", 1000.0, 0.0, 0.05, false },
                                 Probe { "bell lower edge (-3.01 dB)", 1000.0 * (rr - k), -3.0103, 0.1, false },
                                 Probe { "bell upper edge (-3.01 dB)", 1000.0 * (rr + k), -3.0103, 0.1, false },
                                 Probe { "bell at 100 Hz (below -15 dB)", 100.0, -15.0, 0.0, true } })
        {
            const auto run = renderListen (bell, pr.f, total, 0, -1);
            const double got = rmsDb (run.l, tail) - srcDb;
            std::printf ("listen %s: %.3f dB\n", pr.what, got);
            ++checks;
            const bool ok = pr.below ? got < pr.wantDb : std::abs (got - pr.wantDb) <= pr.tol;
            if (! ok) { std::printf ("FAIL: listen %s: %.3f dB\n", pr.what, got); ++failures; }
        }

        {
            const auto run = renderListen (bellCut, 700.0, 8192, 0, -1);
            const auto plain = renderListen (bellCut, 700.0, 8192, -1, -1);
            RookEQProcessor probe;
            bellCut (probe);
            rookeq::Band b;
            b.enabled = true;
            b.shape = rookeq::Shape::bell;
            b.frequencyHz = double (probe.state().getRawParameterValue ("b1_freq")->load());
            b.gainDb = double (probe.state().getRawParameterValue ("b1_gain")->load());
            b.q = double (probe.state().getRawParameterValue ("b1_q")->load());
            rookeq::BandDesign d;
            rookeq::buildListenDesign (b, 48000.0, d);
            rookeq::Biquad bq = d.sections[0];
            int differ = 0;
            double worst = 0.0;
            for (size_t i = 0; i < run.l.size(); ++i)
            {
                const float y = float (bq.processSample (double (plain.l[i])));
                if (i >= 2048)
                {
                    const double dd = std::max (std::abs (double (run.l[i]) - double (y)),
                                                std::abs (double (run.r[i]) - double (y)));
                    if (dd != 0.0) { ++differ; worst = worseOf (worst, dd); }
                }
            }
            std::printf ("listen vs buildListenDesign on the plain output: %d samples differ, worst %.3g\n", differ, worst);
            ++checks;
            if (differ != 0) { std::printf ("FAIL: listen output is not buildListenDesign's\n"); ++failures; }
        }

        {
            auto at3k = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 3000.0f);
                setParam (p, "b1_gain", 0.0f);
                setParam (p, "b1_q", 1.0f);
            };
            const auto run = renderListen (at3k, 1000.0, 48000, 12032, 30208);
            const double sineStep = 0.5 * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
            for (const size_t from : { size_t (12032), size_t (30208) })
            {
                double worst = 0.0;
                for (size_t i = from; i < from + 2000; ++i)
                    worst = worseOf (worst, double (std::abs (run.l[i] - run.l[i - 1])));
                std::printf ("listen %s: worst step %.5f, clean sine %.5f\n",
                             from == 12032 ? "press" : "release", worst, sineStep);
                ++checks;
                if (worst > sineStep * 1.02) { std::printf ("FAIL: listen %s clicks\n", from == 12032 ? "press" : "release"); ++failures; }
            }
            const double after = rmsDb (run.l, 40000) - srcDb;
            ++checks;
            if (std::abs (after) > 0.05) { std::printf ("FAIL: after release the output is %.3f dB, not the plain signal\n", after); ++failures; }
        }

        {
            auto at3k = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 3000.0f);
                setParam (p, "b1_gain", 0.0f);
                setParam (p, "b1_q", 1.0f);
            };
            const auto run = renderListen (at3k, 1000.0, 36864, 4096, -1, false, 20480);
            const double sineStep = 0.5 * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
            double worst = 0.0;
            for (size_t i = 20480; i < 24000; ++i)
                worst = worseOf (worst, double (std::abs (run.l[i] - run.l[i - 1])));
            std::printf ("listen then bypass: worst step %.5f, clean sine %.5f\n", worst, sineStep);
            ++checks;
            if (worst > sineStep * 1.02)
            {
                std::printf ("FAIL: bypassing while listening clicks\n");
                ++failures;
            }
        }

        {
            auto bell3k = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 3000.0f);
                setParam (p, "b1_gain", -18.0f);
                setParam (p, "b1_q", 1.0f);
            };
            const auto run = renderListen (bell3k, 3000.0, 48000, 4096, -1, false, 20480);
            const double after = rmsDb (run.l, 40000) - srcDb;
            std::printf ("bypass while listening settles at %.3f dB\n", after);
            ++checks;
            if (std::abs (after) > 0.1)
            {
                std::printf ("FAIL: bypass never arrived while listening (%.3f dB)\n", after);
                ++failures;
            }
        }

        {
            auto lowCut = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::lowCut)));
                setParam (p, "b1_freq", 200.0f);
                setParam (p, "b1_slope", 24.0f);
            };
            struct CutProbe { double f, wantDb, tol; bool below; };
            for (const CutProbe& pr : { CutProbe { 2000.0, 0.0, 0.2, false },
                                        CutProbe { 200.0, -6.0206, 0.2, false },
                                        CutProbe { 30.0, -40.0, 0.0, true } })
            {
                const auto run = renderListen (lowCut, pr.f, total, 0, -1);
                const double got = rmsDb (run.l, tail) - srcDb;
                std::printf ("listen low cut at %.0f Hz: %.3f dB\n", pr.f, got);
                ++checks;
                const bool ok = pr.below ? got < pr.wantDb : std::abs (got - pr.wantDb) <= pr.tol;
                if (! ok) { std::printf ("FAIL: low-cut listen at %.0f Hz: %.3f dB\n", pr.f, got); ++failures; }
            }
        }

        {
            auto side = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 1000.0f);
                setParam (p, "b1_place", 2.0f);
            };
            const auto run = renderListen (side, 1000.0, 8192, 0, -1, true);
            int differ = 0;
            for (size_t i = 2048; i < run.l.size(); ++i)
                if (run.r[i] != -run.l[i]) ++differ;
            ++checks;
            if (differ != 0 || rmsDb (run.l, 2048) < -40.0)
            {
                std::printf ("FAIL: side-band listen is not pure side (%d samples off)\n", differ);
                ++failures;
            }
        }

        {
            auto twoBands = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 3000.0f);
                setParam (p, "b1_gain", 0.0f);
                setParam (p, "b2_on", 1.0f);
                setParam (p, "b2_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b2_freq", 300.0f);
                setParam (p, "b2_gain", 0.0f);
            };
            const auto run = renderListen (twoBands, 1000.0, 40960, 4096, -1, false, -1, 20480, 1);
            const double sineStep = 0.5 * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
            double worst = 0.0;
            for (size_t i = 20480; i < 24576; ++i)
                worst = worseOf (worst, double (std::abs (run.l[i] - run.l[i - 1])));
            std::printf ("listen band switch: worst step %.5f, clean sine %.5f\n", worst, sineStep);
            ++checks;
            if (worst > sineStep * 1.02)
            {
                std::printf ("FAIL: switching bands mid-hold clicks\n");
                ++failures;
            }
        }

        {
            auto bell3k = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 3000.0f);
                setParam (p, "b1_gain", 0.0f);
            };
            RookEQProcessor p;
            applyHostLayout (p);
            setParam (p, "b1_on", 1.0f);
            bell3k (p);
            prepareLikeHost (p, 48000.0, 256);
            juce::AudioBuffer<float> buf (4, 256);
            juce::MidiBuffer midi;
            double phase = 0.0;
            std::vector<float> out;
            for (int done = 0; done < 36864; done += 256)
            {
                if (done == 4096)  p.listenBand.store (0);
                if (done == 20480) setParam (p, "b1_on", 0.0f);
                buf.clear();
                for (int i = 0; i < 256; ++i)
                {
                    const float v = 0.5f * float (std::sin (phase));
                    phase += 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
                    buf.getWritePointer (0)[i] = v;
                    buf.getWritePointer (1)[i] = v;
                }
                p.processBlock (buf, midi);
                for (int i = 0; i < 256; ++i)
                    out.push_back (buf.getReadPointer (0)[i]);
            }
            const double sineStep = 0.5 * 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
            double worst = 0.0;
            for (size_t i = 20480; i < 24576; ++i)
                worst = worseOf (worst, double (std::abs (out[i] - out[i - 1])));
            size_t worstAt = 0;
            for (size_t i = 20480; i < 24576; ++i)
                if (double (std::abs (out[i] - out[i - 1])) >= worst) worstAt = i;
            std::printf ("band off while listening: worst step %.5f at %d (%.4f -> %.4f), clean sine %.5f\n",
                         worst, int (worstAt), out[worstAt - 1], out[worstAt], sineStep);
            ++checks;
            if (worst > sineStep * 1.02)
            {
                std::printf ("FAIL: switching the listened band off clicks\n");
                ++failures;
            }
        }

        {
            auto offBand = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 1000.0f);
                setParam (p, "b1_on", 0.0f);
            };
            const auto held = renderListen (offBand, 440.0, 8192, 0, -1);
            const auto plain = renderListen (offBand, 440.0, 8192, -1, -1);
            ++checks;
            if (held.l != plain.l || held.r != plain.r)
            {
                std::printf ("FAIL: listening on an OFF band changed the output\n");
                ++failures;
            }
        }

        {
            auto sideBand = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 1000.0f);
                setParam (p, "b1_place", 2.0f);
            };
            const auto held = renderListen (sideBand, 1000.0, 16384, 0, -1, false, -1, -1, 1, true);
            const auto plain = renderListen (sideBand, 1000.0, 16384, -1, -1, false, -1, -1, 1, true);
            ++checks;
            if (held.l.empty() || held.l != plain.l)
            {
                std::printf ("FAIL: a side band's listen on a mono host is not inert\n");
                ++failures;
            }
        }

        {
            auto lowShelf = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::lowShelf)));
                setParam (p, "b1_freq", 150.0f);
                setParam (p, "b1_gain", 0.0f);
            };
            struct ShelfProbe { double f, wantDb, tol; bool below; };
            for (const ShelfProbe& pr : { ShelfProbe { 150.0, -3.0103, 0.15, false },
                                          ShelfProbe { 37.5, -0.5, 0.0, false },
                                          ShelfProbe { 600.0, -18.0, 0.0, true } })
            {
                const auto run = renderListen (lowShelf, pr.f, total, 0, -1);
                const double got = rmsDb (run.l, tail) - srcDb;
                std::printf ("listen low shelf at %.1f Hz: %.3f dB\n", pr.f, got);
                ++checks;
                const bool ok = pr.below ? got < pr.wantDb
                                         : (pr.f == 37.5 ? got > pr.wantDb
                                                         : std::abs (got - pr.wantDb) <= pr.tol);
                if (! ok)
                {
                    std::printf ("FAIL: shelf listen at %.1f Hz: %.3f dB\n", pr.f, got);
                    ++failures;
                }
            }
        }

        {
            auto tilt = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::tiltShelf)));
                setParam (p, "b1_gain", 6.0f);
            };
            const auto held = renderListen (tilt, 440.0, 8192, 0, -1);
            const auto plain = renderListen (tilt, 440.0, 8192, -1, -1);
            ++checks;
            if (held.l != plain.l || held.r != plain.r)
            {
                std::printf ("FAIL: listening on a tilt changed the output\n");
                ++failures;
            }
        }

        if (failures == before)
            std::printf ("PASS: band listen plays the shared listen design on the EQ'd output,"
                         " -3 dB at its edges, clickless in and out, side-true, inert on tilt\n");
    }

    {
        const int before = failures;
        for (const double sr : { 44100.0, 96000.0 })
        {
            auto bellFlat = [] (RookEQProcessor& p)
            {
                setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
                setParam (p, "b1_freq", 1000.0f);
                setParam (p, "b1_gain", 0.0f);
                setParam (p, "b1_q", 1.4f);
            };
            const int total = int (sr);
            const size_t tail = size_t (sr / 2.0);
            const double srcDb2 = 20.0 * std::log10 (0.5 / std::sqrt (2.0));
            const double qLis2 = 1.4 * rookeq::design::qConventionScale;
            const double k2 = 1.0 / (2.0 * qLis2), r2 = std::sqrt (1.0 + k2 * k2);

            const auto centre = renderListen (bellFlat, 1000.0, total, 0, -1, false, -1, -1, 1, false, sr);
            const auto edge = renderListen (bellFlat, 1000.0 * (r2 + k2), total, 0, -1, false, -1, -1, 1, false, sr);
            const double centreDb = rmsDb (centre.l, tail) - srcDb2;
            const double edgeDb = rmsDb (edge.l, tail) - srcDb2;
            std::printf ("listen at %.0f Hz: centre %.3f dB, upper edge %.3f dB\n", sr, centreDb, edgeDb);
            ++checks;
            if (std::abs (centreDb) > 0.1 || std::abs (edgeDb + 3.0103) > 0.15)
            {
                std::printf ("FAIL: listen edges are wrong at %.0f Hz\n", sr);
                ++failures;
            }

            const auto run = renderListen (bellFlat, 1000.0, int (sr), int (sr / 4.0), -1,
                                           false, -1, -1, 1, false, sr);
            const double sineStep = 0.5 * 2.0 * juce::MathConstants<double>::pi * 1000.0 / sr;
            double worst = 0.0;
            const size_t from = size_t (sr / 4.0);
            for (size_t i = from; i < from + size_t (sr / 12.0); ++i)
                worst = worseOf (worst, double (std::abs (run.l[i] - run.l[i - 1])));
            ++checks;
            if (worst > sineStep * 1.02)
            {
                std::printf ("FAIL: listen press clicks at %.0f Hz (%.5f vs %.5f)\n", sr, worst, sineStep);
                ++failures;
            }
        }
        if (failures == before)
            std::printf ("PASS: listen holds its edges and its silence at 44.1 and 96 kHz\n");
    }

    {
        const int before = failures;
        const double halfPowerDb = -10.0 * std::log10 (2.0);
        struct EdgeCase { const char* what; rookeq::Shape shape; double f0, q; int slope; bool wantLo, wantHi; };
        for (const EdgeCase& c : { EdgeCase { "bell 1 kHz Q 1.4", rookeq::Shape::bell, 1000.0, 1.4, 12, true, true },
                                   EdgeCase { "notch 60 Hz Q 8", rookeq::Shape::notch, 60.0, 8.0, 12, true, true },
                                   EdgeCase { "low shelf 150 Hz", rookeq::Shape::lowShelf, 150.0, 0.7, 12, false, true },
                                   EdgeCase { "high shelf 8 kHz", rookeq::Shape::highShelf, 8000.0, 0.7, 12, true, false },
                                   EdgeCase { "low cut 80 Hz 48 dB/oct", rookeq::Shape::lowCut, 80.0, 1.0, 48, true, false },
                                   EdgeCase { "high cut 12 kHz 6 dB/oct", rookeq::Shape::highCut, 12000.0, 1.0, 6, false, true } })
        {
            rookeq::Band b;
            b.enabled = true; b.shape = c.shape; b.frequencyHz = c.f0; b.q = c.q; b.slopeDbPerOct = c.slope;
            rookeq::BandDesign d;
            rookeq::buildListenDesign (b, 48000.0, d);
            double lo = 0.0, hi = 0.0;
            rookeq::listenEdgesHz (d, c.f0, 48000.0, lo, hi);
            auto magDb = [&] (double f)
            {
                double db = 0.0;
                for (int k = 0; k < d.numSections; ++k)
                    db += 20.0 * std::log10 (std::abs (d.sections[k].response (2.0 * juce::MathConstants<double>::pi * f / 48000.0)));
                return db;
            };
            std::printf ("listen edges %s: %.2f Hz .. %.2f Hz\n", c.what, lo, hi);
            ++checks;
            const bool shapeOk = (lo > 0.0) == c.wantLo && (hi > 0.0) == c.wantHi;
            const bool loOk = lo <= 0.0 || std::abs (magDb (lo) - halfPowerDb) < 1.0e-6;
            const bool hiOk = hi <= 0.0 || std::abs (magDb (hi) - halfPowerDb) < 1.0e-6;
            if (! (shapeOk && loOk && hiOk))
            {
                std::printf ("FAIL: listen edges for %s are not the design's -3.01 dB points\n", c.what);
                ++failures;
            }
        }
        {
            rookeq::Band b;
            b.enabled = true; b.shape = rookeq::Shape::bell; b.frequencyHz = 1000.0; b.q = 1.4;
            rookeq::BandDesign d;
            rookeq::buildListenDesign (b, 48000.0, d);
            double lo = 0.0, hi = 0.0;
            rookeq::listenEdgesHz (d, 1000.0, 48000.0, lo, hi);
            ++checks;
            const double qs = 1.4 * rookeq::design::qConventionScale;
            const double wantRatio = (std::sqrt (1.0 + 1.0 / (4.0 * qs * qs)) + 1.0 / (2.0 * qs))
                                   / (std::sqrt (1.0 + 1.0 / (4.0 * qs * qs)) - 1.0 / (2.0 * qs));
            if (! (std::abs (std::sqrt (lo * hi) - 1000.0) < 5.0 && std::abs (hi / lo / wantRatio - 1.0) < 0.02))
            {
                std::printf ("FAIL: bell listen edges %.2f .. %.2f are not the analog band-pass edges about 1 kHz\n", lo, hi);
                ++failures;
            }
        }
        if (failures == before)
            std::printf ("PASS: listen range edges are the listen design's own -3.01 dB points\n");
    }

    {
        const int before = failures;
        auto expectP = [&] (bool ok, const char* what)
        {
            ++checks;
            if (! ok) { std::printf ("FAIL: %s\n", what); ++failures; }
        };

        auto fresh = [] (RookEQProcessor& p)
        {
            applyHostLayout (p);
            prepareLikeHost (p, 48000.0, 256);
        };

        auto chunkFromText = [] (const std::string& text)
        {
            juce::MemoryBlock out;
            juce::MemoryOutputStream mo (out, false);
            mo.writeInt (0x21324356);
            mo.writeInt (int (text.size()));
            mo.write (text.data(), text.size());
            mo.writeByte (0);
            mo.flush();
            return out;
        };

        {
            RookEQProcessor p; fresh (p);
            juce::MemoryBlock good;
            p.getStateInformation (good);
            const int r0 = p.stateReloads.load();
            p.setStateInformation (good.getData(), int (good.getSize()));
            expectP (p.stateReloads.load() == r0 + 1, "a valid state chunk no longer loads");
        }

        {
            RookEQProcessor p; fresh (p);
            std::string text = "<PARAMS>";
            for (int i = 0; i < 10000; ++i) text += "<a>";
            for (int i = 0; i < 10000; ++i) text += "</a>";
            text += "</PARAMS>";
            const auto chunk = chunkFromText (text);
            const int r0 = p.stateReloads.load();
            p.setStateInformation (chunk.getData(), int (chunk.getSize()));
            expectP (p.stateReloads.load() == r0, "a 10,000-deep state chunk was not refused");
        }

        {
            RookEQProcessor p; fresh (p);
            juce::MemoryBlock good;
            p.getStateInformation (good);
            auto xml = juce::AudioProcessor::getXmlFromBinary (good.getData(), int (good.getSize()));
            for (auto* child : xml->getChildIterator())
                if (child->hasAttribute ("value"))
                    child->setAttribute ("value", "nan");
            juce::MemoryBlock blob;
            juce::AudioProcessor::copyXmlToBinary (*xml, blob);
            p.setStateInformation (blob.getData(), int (blob.getSize()));
            int bad = 0;
            for (auto* param : p.getParameters())
                if (! std::isfinite (param->getValue()))
                    ++bad;
            std::printf ("state value=\"nan\": %d non-finite parameters\n", bad);
            expectP (bad == 0, "value=\"nan\" in a state chunk reached a parameter");
        }

        for (int view : { -1, 7 })
        {
            RookEQProcessor p; fresh (p);
            juce::MemoryBlock good;
            p.getStateInformation (good);
            auto xml = juce::AudioProcessor::getXmlFromBinary (good.getData(), int (good.getSize()));
            xml->setAttribute ("editorView", view);
            juce::MemoryBlock blob;
            juce::AudioProcessor::copyXmlToBinary (*xml, blob);
            p.setStateInformation (blob.getData(), int (blob.getSize()));
            const int want = view < 0 ? 0 : 2;
            expectP (p.editorView.load() == want, "an out-of-range editorView was not clamped");
        }

        // A resonant cut rings for Q/(pi*f0) = 318 ms.
        auto resonantCut = [] (RookEQProcessor& p)
        {
            setParam (p, "b1_on", 1.0f);
            setParam (p, "b1_shape", float (int (rookeq::Shape::lowCut)));
            setParam (p, "b1_freq", 40.0f);
            setParam (p, "b1_q", 40.0f);
            setParam (p, "b1_slope", 12.0f);
        };
        auto pump = [] (RookEQProcessor& p, int blocks, bool tone, double& phase)
        {
            juce::AudioBuffer<float> b (4, 256);
            juce::MidiBuffer midi;
            float worst = 0.0f;
            for (int k = 0; k < blocks; ++k)
            {
                b.clear();
                if (tone)
                    for (int i = 0; i < 256; ++i)
                    {
                        const float v = float (0.5 * std::sin (phase));
                        phase += 2.0 * juce::MathConstants<double>::pi * 60.0 / 48000.0;
                        b.setSample (0, i, v);
                        b.setSample (1, i, v);
                    }
                p.processBlock (b, midi);
                worst = juce::jmax (worst, b.getMagnitude (0, 0, 256), b.getMagnitude (1, 0, 256));
            }
            return worst;
        };

        {
            RookEQProcessor p; fresh (p);
            resonantCut (p);
            double ph = 0.0;
            pump (p, 190, true, ph);
            setParam (p, "bypass", 1.0f);
            pump (p, 40, false, ph);
            setParam (p, "bypass", 0.0f);
            const float tail = pump (p, 40, false, ph);
            std::printf ("un-bypass onto silence: peak %.3g\n", tail);
            expectP (tail < 1.0e-6f, "un-bypassing released a frozen filter tail");

            pump (p, 190, true, ph);
            setParam (p, "bypass", 1.0f);
            pump (p, 40, false, ph);
            setParam (p, "bypass", 0.0f);
            const float tail2 = pump (p, 40, false, ph);
            expectP (tail2 < 1.0e-6f, "a second bypass released a frozen filter tail");
        }

        {
            RookEQProcessor p; fresh (p);
            resonantCut (p);
            double ph = 0.0;
            pump (p, 190, true, ph);
            p.reset();
            const float tail = pump (p, 40, false, ph);
            std::printf ("after reset(), silence in: peak %.3g\n", tail);
            expectP (tail < 1.0e-6f, "reset() left the filter ringing");
        }

        {
            RookEQProcessor p; fresh (p);
            for (int i = 1; i <= 12; ++i)
                setParam (p, "b" + juce::String (i) + "_on", 0.0f);
            expectP (p.getTailLengthSeconds() >= 0.050 && p.getTailLengthSeconds() < 0.051,
                     "disabled bands retain the existing toggle fade allowance");
            struct TailCase { int shape, bands; float hz, gain, q, slope; };
            const TailCase cases[] = {
                { 0, 1, 100, 30, 40, 12 }, { 1, 1, 100, 30, 40, 12 },
                { 7, 1, 100, 0, 0.025f, 12 }, { 6, 1, 100, 0, 0.025f, 6 },
                { 7, 1, 100, 0, 40, 96 }, { 7, 2, 100, 0, 40, 12 },
                { 7, 12, 1000, 0, 40, 12 }, { 0, 1, 20000, 30, 40, 12 }
            };
            for (double sr : { 32000.0, 48000.0, 96000.0 })
                for (const auto& c : cases)
                {
                    RookEQProcessor eq;
                    applyHostLayout (eq);
                    for (int band = 1; band <= c.bands; ++band)
                    {
                        const auto id = "b" + juce::String (band) + "_";
                        setParam (eq, id + "on", 1.0f);
                        setParam (eq, id + "shape", float (c.shape));
                        setParam (eq, id + "freq", c.hz);
                        setParam (eq, id + "gain", c.gain);
                        setParam (eq, id + "q", c.q);
                        setParam (eq, id + "slope", c.slope);
                    }
                    prepareLikeHost (eq, sr, 256);
                    const double report = eq.getTailLengthSeconds();
                    expectP (std::isfinite (report) && report > 0.0 && report < 120.0,
                             "tail report is not a usable finite duration");
                    if (! std::isfinite (report) || report <= 0.0 || report >= 120.0) continue;
                    const int excite = int (4 * sr), end = int (std::ceil ((report + 1.0) * sr));
                    juce::AudioBuffer<float> buffer (4, 256);
                    juce::MidiBuffer midi;
                    const double level = c.bands == 12 ? 1.0e-18 : 0.01;
                    double peak = 0.0, after = 0.0;
                    for (int done = -excite; done < end;)
                    {
                        int n = std::min (256, end - done);
                        if (done < 0) n = std::min (n, -done);
                        buffer.clear();
                        for (int i = 0; done < 0 && i < n; ++i)
                        {
                            const float x = float (level * std::cos (2.0 * juce::MathConstants<double>::pi
                                * std::min (double (c.hz), 0.49 * sr) * (done + i) / sr));
                            buffer.setSample (0, i, x);
                            buffer.setSample (1, i, x);
                        }
                        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 4, n);
                        eq.processBlock (view, midi);
                        for (int i = 0; done >= 0 && i < n; ++i)
                        {
                            const double v = std::max (std::abs (double (view.getSample (0, i))),
                                                       std::abs (double (view.getSample (1, i))));
                            peak = std::max (peak, v);
                            if (done + i >= int (std::ceil (report * sr))) after = std::max (after, v);
                        }
                        done += n;
                    }
                    std::printf ("tail coverage %.0f Hz, shape %d, bands %d: report %.6f s, peak %.9g, after %.9g\n",
                                 sr, c.shape, c.bands, report, peak, after);
                    expectP (peak > 1.0e-10 && std::isfinite (peak), "tail coverage render is silent or invalid");
                    expectP (after <= peak * 0.001, "reported tail truncates the rendered -60 dB decay");
                    expectP (after <= 1.0e-6, "reported tail truncates output above -120 dBFS");
                }
        }

        {
            RookEQProcessor p; fresh (p);
            juce::AudioBuffer<float> b (4, 256);
            juce::MidiBuffer midi;
            b.clear();
            for (int i = 0; i < 256; ++i) { b.setSample (0, i, 0.9f); b.setSample (1, i, 0.9f); }
            p.processBlock (b, midi);
            prepareLikeHost (p, 48000.0, 256);
            expectP (p.inputLevels().drain (0) == 0.0f && p.outputLevels().drain (0) == 0.0f,
                     "prepareToPlay left a stale meter peak");
        }

        {
            auto run = [] (RookEQProcessor& p, bool warmUp)
            {
                configureDynamicBell (p);
                juce::AudioBuffer<float> b (4, 256);
                juce::MidiBuffer midi;
                double ph = 0.0;
                auto tone = [&]
                {
                    b.clear();
                    for (int i = 0; i < 256; ++i)
                    {
                        const float v = float (0.3 * std::sin (ph));
                        ph += 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0;
                        for (int c = 0; c < 4; ++c) b.setSample (c, i, v);
                    }
                };
                if (warmUp)
                {
                    p.auditionBand.store (0);
                    p.listenBand.store (0);
                    for (int k = 0; k < 60; ++k) { tone(); p.processBlock (b, midi); }
                    p.auditionBand.store (-1);
                    p.listenBand.store (-1);
                    prepareLikeHost (p, 48000.0, 256);
                }
                ph = 0.0;
                tone();
                p.processBlock (b, midi);
                return std::vector<float> (b.getReadPointer (0), b.getReadPointer (0) + 256);
            };

            RookEQProcessor used; fresh (used);
            RookEQProcessor clean; fresh (clean);
            const auto a = run (used, true);
            const auto c = run (clean, false);
            float worst = 0.0f;
            for (size_t i = 0; i < a.size(); ++i)
                worst = juce::jmax (worst, std::abs (a[i] - c[i]));
            std::printf ("re-prepared vs fresh, first block: worst difference %.3g\n", worst);
            expectP (worst < 1.0e-6f, "prepareToPlay left state that changes the sound");
        }

        {
            int wrong = 0;
            for (int s = 0; s <= 7; ++s)
            {
                RookEQProcessor p;
                applyHostLayout (p);
                setParam (p, "b1_on", 1.0f);
                setParam (p, "b1_shape", float (s));
                setParam (p, "b1_freq", 1000.0f);
                setParam (p, "b1_gain", 6.0f);
                setParam (p, "b1_q", 1.0f);
                setParam (p, "b1_slope", 24.0f);
                prepareLikeHost (p, 48000.0, 256);

                auto raw = [&] (const char* id)
                {
                    return double (p.state().getRawParameterValue (juce::String ("b1_") + id)->load());
                };
                rookeq::Band b;
                b.enabled = true; b.shape = static_cast<rookeq::Shape> (s);
                b.frequencyHz = raw ("freq"); b.gainDb = raw ("gain");
                b.q = raw ("q"); b.slopeDbPerOct = raw ("slope");
                rookeq::BandDesign d;
                d.build (b, 48000.0);
                for (double f : { 100.0, 1000.0, 10000.0 })
                {
                    double mag = 1.0;
                    for (int k = 0; k < d.numSections; ++k)
                        mag *= std::abs (d.sections[k].response (
                                   2.0 * juce::MathConstants<double>::pi * f / 48000.0));
                    const double got = p.magnitudeDb (f), want = 20.0 * std::log10 (mag);
                    if (got < -120.0 && want < -120.0)
                        continue;
                    if (std::abs (got - want) > 1.0e-6)
                    {
                        std::printf ("shape %d at %.0f Hz: DSP %.6f dB, direct %.6f dB\n",
                                     s, f, got, want);
                        ++wrong;
                    }
                }
            }
            expectP (wrong == 0, "a shape parameter reached the DSP as a different shape");
        }

        {
            RookEQProcessor p; fresh (p);
            juce::AudioBuffer<float> b (4, 256);
            juce::MidiBuffer midi;
            b.clear();
            for (int i = 0; i < 256; ++i) { b.setSample (0, i, 0.3f); b.setSample (1, i, 0.3f); }
            b.setSample (0, 100, std::numeric_limits<float>::quiet_NaN());
            p.processBlock (b, midi);
            bool finite = true;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                    finite = finite && std::isfinite (b.getSample (c, i));
            expectP (finite && b.getMagnitude (0, 0, 256) <= 0.3001f,
                     "a NaN input sample came out as anything but silence");
        }

        for (float trim : { -72.0f, -60.0f })
        {
            RookEQProcessor p;
            applyHostLayout (p);
            setParam (p, "outgain", trim);
            prepareLikeHost (p, 48000.0, 256);
            juce::AudioBuffer<float> b (4, 256);
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int k = 0; k < 4; ++k)
            {
                b.clear();
                for (int i = 0; i < 256; ++i) { b.setSample (0, i, 0.5f); b.setSample (1, i, 0.5f); }
                p.processBlock (b, midi);
                peak = b.getMagnitude (0, 0, 256);
            }
            const float want = trim <= -72.0f ? 0.0f : 0.5f * std::pow (10.0f, trim / 20.0f);
            std::printf ("outgain %.0f dB: peak %.3g (want %.3g)\n", trim, peak, want);
            expectP (std::abs (peak - want) <= want * 1.0e-3f + 1.0e-9f,
                     "the output trim's floor is not where it should be");
        }

        {
            auto tryLayout = [] (juce::AudioChannelSet in, juce::AudioChannelSet sc,
                                 juce::AudioChannelSet out)
            {
                RookEQProcessor p;
                juce::AudioProcessor::BusesLayout l;
                l.inputBuses.add (in);
                l.inputBuses.add (sc);
                l.outputBuses.add (out);
                return p.checkBusesLayoutSupported (l);
            };
            using CS = juce::AudioChannelSet;
            expectP (tryLayout (CS::stereo(), CS::stereo(), CS::stereo()),   "stereo with a stereo sidechain was refused");
            expectP (tryLayout (CS::mono(), CS::disabled(), CS::mono()),     "mono with no sidechain was refused");
            expectP (! tryLayout (CS::mono(), CS::disabled(), CS::stereo()), "mono in, stereo out was accepted");
            expectP (! tryLayout (CS::stereo(), CS::disabled(), CS::mono()), "stereo in, mono out was accepted");
            expectP (! tryLayout (CS::create5point1(), CS::disabled(), CS::create5point1()),
                     "a 5.1 bus was accepted");
            expectP (! tryLayout (CS::stereo(), CS::quadraphonic(), CS::stereo()),
                     "a quad sidechain was accepted");
        }

        {
            RookEQProcessor p;
            auto def = [&] (const char* id)
            {
                auto* rp = p.state().getParameter (juce::String ("b1_") + id);
                return rp == nullptr ? -9999.0f : rp->convertFrom0to1 (rp->getDefaultValue());
            };
            expectP (def ("on") == 0.0f,             "a band does not default to off");
            expectP (def ("gain") == 0.0f,           "band gain does not default to 0 dB");
            expectP (std::abs (def ("q") - 1.0f) < 1.0e-5f, "Q does not default to 1");
            expectP (def ("slope") == 12.0f,         "slope does not default to 12 dB/oct");
            expectP (def ("dynthresh") == -12.0f,    "dynamics threshold does not default to -12 dB");
            expectP (def ("dynattack") == 20.0f,     "dynamics attack does not default to 20 ms");
            expectP (def ("dynrelease") == 40.0f,    "dynamics release does not default to 40 ms");
        }

       #if ROOKEQ_ENABLE_LOGGING
        expectP (rookeq::ProblemReporter::outboxDirectory().isAChildOf (juce::File::getCurrentWorkingDirectory()),
                 "headless report outbox escaped the test directory");
       #endif

        if (failures == before)
            std::printf ("PASS: hostile state, bypass, reset and tail length\n");
    }

    // Band changes release the previous source using current key samples.
    for (double sr : { 48000.0, 96000.0 })
        for (bool ragged : { false, true })
        {
            constexpr int eventAt = 4096, total = eventAt + 6144;
            const auto held = renderAuditionEvent (AuditionEvent::holdFirst, sr, ragged);
            const auto second = renderAuditionEvent (AuditionEvent::holdSecond, sr, ragged);
            const auto normal = renderAuditionEvent (AuditionEvent::normal, sr, ragged);
            auto expectAudition = [&] (bool ok, const char* label, double error)
            {
                ++checks;
                if (! ok) ++failures;
                std::printf ("%s: audition %s @ %.0f Hz, %s callbacks (error %.8g)\n",
                             ok ? "PASS" : "FAIL", label, sr, ragged ? "ragged" : "regular", error);
            };
            if (held.l.size() != total || second.l.size() != total || normal.l.size() != total)
            {
                expectAudition (false, "reference render completed", 1.0);
                continue;
            }
            for (auto event : { AuditionEvent::release, AuditionEvent::switchBand, AuditionEvent::bypass })
            {
                const auto actual = renderAuditionEvent (event, sr, ragged);
                double fadeError = 0.0, settledError = 0.0;
                if (actual.l.size() != total)
                    fadeError = settledError = 1.0;
                else
                    for (int i = eventAt; i < total; ++i)
                        for (int ch = 0; ch < 2; ++ch)
                        {
                            const auto& got = ch == 0 ? actual.l : actual.r;
                            const auto& old = ch == 0 ? held.l : held.r;
                            const auto& dry = ch == 0 ? normal.l : normal.r;
                            const double mix = std::max (0.0, 1.0 - double (i - eventAt + 1) / (0.015 * sr));
                            if (i < eventAt + int (0.015 * sr))
                                fadeError = worseOf (fadeError, std::abs (got[size_t (i)]
                                    - (old[size_t (i)] * mix + dry[size_t (i)] * (1.0 - mix))));
                            if (i >= eventAt + int (0.05 * sr))
                            {
                                const auto& final = event == AuditionEvent::switchBand
                                                  ? (ch == 0 ? second.l : second.r) : dry;
                                settledError = worseOf (settledError, std::abs (double (got[size_t (i)]) - final[size_t (i)]));
                            }
                        }
                const char* label = event == AuditionEvent::release ? "release uses live samples"
                                  : event == AuditionEvent::switchBand ? "switch fades the previous source"
                                  : "bypass fades the held source";
                expectAudition (fadeError < 2.0e-5 && settledError < 2.0e-5,
                                label, std::max (fadeError, settledError));
            }
            // Unity trims would hide a stalled bypass ramp.
            {
                const auto actual = renderAuditionEvent (AuditionEvent::bypass, sr, ragged, -12.0f);
                const auto processed = renderAuditionEvent (AuditionEvent::normal, sr, ragged, -12.0f);
                double fadeError = 0.0, settledError = 0.0;
                if (actual.l.size() != total || processed.l.size() != total)
                    fadeError = settledError = 1.0;
                else
                    for (int i = eventAt; i < total; ++i)
                        for (int ch = 0; ch < 2; ++ch)
                        {
                            const auto& got = ch == 0 ? actual.l : actual.r;
                            const auto& detector = ch == 0 ? held.l : held.r;
                            const auto& trimmed = ch == 0 ? processed.l : processed.r;
                            const auto& raw = ch == 0 ? normal.l : normal.r;
                            const double mix = std::max (0.0, 1.0 - double (i - eventAt + 1) / (0.015 * sr));
                            if (i < eventAt + int (0.015 * sr))
                                fadeError = worseOf (fadeError, std::abs (got[size_t (i)]
                                    - (detector[size_t (i)] * mix + trimmed[size_t (i)] * (1.0 - mix))));
                            if (i >= eventAt + int (0.05 * sr))
                                settledError = worseOf (settledError, std::abs (double (got[size_t (i)]) - raw[size_t (i)]));
                        }
                expectAudition (fadeError < 2.0e-5 && settledError < 2.0e-5,
                                "bypass releases to trimmed output before reaching raw input",
                                std::max (fadeError, settledError));
            }
            {
                const auto actual = renderAuditionEvent (AuditionEvent::resetWithMain, sr, ragged);
                const auto reference = renderAuditionEvent (AuditionEvent::normalReset, sr, ragged);
                double error = actual.l.size() == total && reference.l.size() == total ? 0.0 : 1.0;
                if (error == 0.0)
                    for (int i = eventAt; i < total; ++i)
                    {
                        error = worseOf (error, std::abs (double (actual.l[size_t (i)]) - reference.l[size_t (i)]));
                        error = worseOf (error, std::abs (double (actual.r[size_t (i)]) - reference.r[size_t (i)]));
                    }
                expectAudition (error < 1.0e-7, "reset restores main audio immediately after release", error);
            }
            for (auto event : { AuditionEvent::reset, AuditionEvent::prepare, AuditionEvent::bypassCycle })
            {
                const auto actual = renderAuditionEvent (event, sr, ragged);
                double tail = actual.l.size() == total ? 0.0 : 1.0;
                const int silenceAt = event == AuditionEvent::bypassCycle ? eventAt + 4608 : eventAt;
                for (size_t i = size_t (silenceAt); i < actual.l.size(); ++i)
                {
                    tail = worseOf (tail, std::abs (double (actual.l[i])));
                    tail = worseOf (tail, std::abs (double (actual.r[i])));
                }
                expectAudition (tail < 1.0e-7,
                                event == AuditionEvent::reset ? "reset clears a released audition"
                              : event == AuditionEvent::prepare ? "prepare clears a released audition"
                                                              : "release while bypassed cannot replay on resume", tail);
            }
        }

    {
        auto expectUndo = [&] (bool ok, const char* label)
        {
            ++checks;
            if (! ok) { ++failures; std::printf ("FAIL undo %s\n", label); }
        };

        RookEQProcessor p;
        applyHostLayout (p);
        auto value = [&] (const char* id)
        {
            return p.state().getRawParameterValue (id)->load();
        };

        const float defaultOn = value ("b1_on");
        const float defaultFreq = value ("b1_freq");
        p.beginUndoableEdit ("Create band");
        setParam (p, "b1_on", 1.0f);
        setParam (p, "b1_freq", 440.0f);
        setParam (p, "b1_freq", 880.0f);
        p.editorView = 2;
        p.setPresetName ("Undo Fixture");
        p.endUndoableEdit();

        expectUndo (p.canUndo() && ! p.canRedo() && p.undoDescription() == "Create band",
                    "a grouped edit creates one named undo action");
        expectUndo (p.undo(), "the grouped edit undoes");
        expectUndo (value ("b1_on") == defaultOn && value ("b1_freq") == defaultFreq
                        && p.editorView.load() == RookEQProcessor::Defaults::editorView
                        && p.presetName().isEmpty(),
                    "undo restores parameters and plugin-owned state");
        expectUndo (! p.canUndo() && p.canRedo(), "one grouped edit needs exactly one undo");
        expectUndo (p.redo(), "the grouped edit redoes");
        expectUndo (value ("b1_on") == 1.0f && std::abs (value ("b1_freq") - 880.0f) < 0.01f
                        && p.editorView.load() == 2 && p.presetName() == "Undo Fixture",
                    "redo restores the complete edited state");

        auto* gain = p.state().getParameter ("b1_gain");
        gain->beginChangeGesture();
        gain->setValueNotifyingHost (gain->convertTo0to1 (3.0f));
        gain->setValueNotifyingHost (gain->convertTo0to1 (6.0f));
        gain->endChangeGesture();
        expectUndo (p.undoDescription() == "Edit Band 1 Gain", "a parameter gesture names one action");
        expectUndo (p.undo() && std::abs (value ("b1_gain")) < 0.01f,
                    "one undo reverses a whole multi-update gesture");
        expectUndo (p.redo() && std::abs (value ("b1_gain") - 6.0f) < 0.01f,
                    "redo restores the gesture endpoint");

        juce::MemoryBlock recalled;
        p.getStateInformation (recalled);
        p.beginUndoableEdit ("Temporary");
        setParam (p, "b1_gain", -4.0f);
        p.endUndoableEdit();
        p.setStateInformation (recalled.getData(), int (recalled.getSize()));
        expectUndo (! p.canUndo() && ! p.canRedo(), "external state recall clears local history");

        const auto beforeNoOp = p.undoDescription();
        gain->beginChangeGesture();
        gain->endChangeGesture();
        expectUndo (! p.canUndo() && p.undoDescription() == beforeNoOp,
                    "a no-op gesture creates no history");
    }

    auditionSourceChecks (checks, failures);
    runComparisonChecks (checks, failures);

    {
        auto expectTrim = [&] (bool ok, const char* label, double error)
        {
            ++checks;
            if (! ok) { ++failures; std::printf ("FAIL trim %s: %.9g\n", label, error); }
        };
        const std::vector<std::vector<int>> patterns = {
            { 32 }, { 64 }, { 512 }, { 2048 }, { 1, 17, 63, 257, 1024, 5, 511 },
            { 0, 1, 0, 17, 63, 0, 1024, 0, 5, 511 }
        };
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (const char* parameter : { "ingain", "outgain" })
                for (int step = 0; step < 4; ++step)
                {
                    const float fromDb = step == 1 ? -12.0f : step == 2 ? -72.0f : 0.0f;
                    const float toDb = step == 0 ? -12.0f : step == 1 ? 6.0f : step == 2 ? 0.0f : -72.0f;
                    const double from = fromDb <= -72.0f ? 0.0 : std::pow (10.0, double (fromDb) / 20.0);
                    const double to = toDb <= -72.0f ? 0.0 : std::pow (10.0, double (toDb) / 20.0);
                    const auto reference = renderTrimStep (sr, 2048, { 1 }, parameter, fromDb, toDb);
                    for (int capacity : { 64, 2048 })
                        for (const auto& pattern : patterns)
                        {
                            const auto actual = renderTrimStep (sr, capacity, pattern, parameter, fromDb, toDb);
                            double partitionError = actual.size() == reference.size() && ! actual.empty() ? 0.0 : 1.0;
                            double modelError = partitionError, routingError = partitionError;
                            const int rampSamples = int (std::floor (0.015 * sr));
                            if (partitionError == 0.0)
                                for (size_t i = 0; i + 3 < actual.size(); i += 4)
                                {
                                    const double fraction = std::min (1.0, double (i / 4 + 1) / double (rampSamples));
                                    modelError = worseOf (modelError, std::abs (double (actual[i]) - 0.25 * (from + (to - from) * fraction)));
                                    for (size_t ch = 0; ch < 4; ++ch)
                                        partitionError = worseOf (partitionError, std::abs (double (actual[i + ch]) - reference[i + ch]));
                                    routingError = worseOf (routingError, std::abs (double (actual[i]) + 2.0 * actual[i + 1]));
                                    routingError = worseOf (routingError, std::abs (double (actual[i + 2]) - double (0.31f)));
                                    routingError = worseOf (routingError, std::abs (double (actual[i + 3]) - double (-0.17f)));
                                }
                            const double targetError = actual.empty() ? 1.0 : std::abs (double (actual[actual.size() - 4]) - 0.25 * to);
                            expectTrim (partitionError < 1.0e-6, "sample trajectory is independent of callbacks and internal splits", partitionError);
                            expectTrim (modelError < 2.0e-5, "linear amplitude ramp lasts 15 ms", modelError);
                            expectTrim (routingError < 1.0e-6, "stereo shares one gain and sidechain is untouched", routingError);
                            expectTrim (targetError < 1.0e-6, "settles at the requested gain, including true mute", targetError);
                        }
                }

        for (bool irregular : { false, true })
            for (int capacity : { 64, 2048 })
                for (int route = 0; route < 3; ++route)
                {
                    auto render = [&] (bool change)
                    {
                        auto p = std::make_unique<RookEQProcessor>();
                        if (! applyHostLayout (*p)) return std::vector<float>();
                        configureDynamicBell (*p);
                        prepareLikeHost (*p, 48000.0, capacity);
                        p->listenBand.store (route == 1 ? 0 : -1);
                        p->auditionBand.store (route == 2 ? 0 : -1);
                        juce::AudioBuffer<float> buffer (4, 2048);
                        juce::MidiBuffer midi;
                        std::vector<float> output;
                        const std::vector<int> pattern = irregular ? std::vector<int> { 1, 17, 63, 1024, 5, 511 } : std::vector<int> { 512 };
                        int done = 0, blockIndex = 0;
                        while (done < 9600)
                        {
                            if (change && done == 4800) setParam (*p, "outgain", -12.0f);
                            int n = std::min (pattern[size_t (blockIndex++) % pattern.size()], 9600 - done);
                            if (done < 4800) n = std::min (n, 4800 - done);
                            for (int i = 0; i < n; ++i)
                            {
                                const float tone = float (std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * double (done + i) / 48000.0));
                                buffer.setSample (0, i, 0.25f * tone); buffer.setSample (1, i, 0.125f * tone);
                                buffer.setSample (2, i, 0.31f * tone); buffer.setSample (3, i, -0.17f * tone);
                            }
                            juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 4, n);
                            p->processBlock (view, midi);
                            for (int i = 0; i < n; ++i)
                                for (int ch = 0; ch < 2; ++ch) output.push_back (view.getSample (ch, i));
                            done += n;
                        }
                        return output;
                    };
                    const auto held = render (false), actual = render (true);
                    double error = actual.size() == held.size() && ! actual.empty() ? 0.0 : 1.0, peak = 0.0;
                    if (error == 0.0)
                        for (size_t i = 9600; i < actual.size(); ++i)
                        {
                            const double fraction = std::min (1.0, double (i / 2 - 4800 + 1) / 720.0);
                            const double gain = route == 2 ? 1.0 : 1.0 + (std::pow (10.0, -12.0 / 20.0) - 1.0) * fraction;
                            error = worseOf (error, std::abs (double (actual[i]) - held[i] * gain));
                            peak = worseOf (peak, std::abs (double (held[i])));
                        }
                    expectTrim (peak > 0.1 && std::isfinite (peak), "normal/listen/audition reference is audible", peak);
                    expectTrim (error < 2.0e-5, route == 2 ? "detector audition ignores output trim"
                                                        : "normal and band-listen output share the trim trajectory", error);
                }

        for (const char* parameter : { "ingain", "outgain" })
            for (bool mono : { false, true })
                for (int event = 0; event < 3; ++event)
                {
                    auto p = std::make_unique<RookEQProcessor>();
                    const bool layoutReady = mono ? applyMonoLayout (*p) : applyHostLayout (*p);
                    prepareLikeHost (*p, 48000.0, 2048);
                    setParam (*p, parameter, -12.0f);
                    juce::AudioBuffer<float> buffer (mono ? 1 : 4, 2048);
                    juce::MidiBuffer midi;
                    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                        for (int i = 0; i < 2048; ++i) buffer.setSample (ch, i, 0.25f);
                    juce::AudioBuffer<float> before (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), 240);
                    p->processBlock (before, midi);
                    const double previous = double (before.getSample (0, 239)) / 0.25;
                    if (event == 0) p->reset();
                    if (event == 1) prepareLikeHost (*p, 96000.0, 64);
                    if (event == 2) setParam (*p, parameter, 6.0f);
                    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                        for (int i = 0; i < 2048; ++i) buffer.setSample (ch, i, 0.25f);
                    p->processBlock (buffer, midi);
                    double error = layoutReady ? 0.0 : 1.0;
                    for (int i = 0; i < 2048; ++i)
                    {
                        const double gain = event == 2 ? previous + (std::pow (10.0, 6.0 / 20.0) - previous)
                            * std::min (1.0, double (i + 1) / 720.0) : std::pow (10.0, -12.0 / 20.0);
                        error = worseOf (error, std::abs (double (buffer.getSample (0, i)) - 0.25 * gain));
                    }
                    expectTrim (error < 2.0e-5, event == 2 ? "mid-ramp retarget starts continuously from current gain"
                                                        : "reset and re-prepare snap to current parameter gain", error);
                }

        for (const char* parameter : { "ingain", "outgain" })
        {
            auto render = [&] (int pause, bool alreadySettled)
            {
                auto p = std::make_unique<RookEQProcessor>();
                if (! applyHostLayout (*p)) return std::vector<float>();
                if (alreadySettled) setParam (*p, parameter, -12.0f);
                prepareLikeHost (*p, 48000.0, 64);
                juce::AudioBuffer<float> buffer (4, 32);
                juce::MidiBuffer midi;
                const int resume = 4800 + pause, total = resume + 2400;
                std::vector<float> output;
                for (int done = 0; done < total;)
                {
                    if (done == 2400) setParam (*p, "bypass", 1.0f);
                    if (done == 2880) setParam (*p, parameter, -12.0f);
                    if (done == resume) setParam (*p, "bypass", 0.0f);
                    int n = std::min (32, total - done);
                    for (int boundary : { 2400, 2880, resume })
                        if (done < boundary) n = std::min (n, boundary - done);
                    for (int ch = 0; ch < 4; ++ch)
                        for (int i = 0; i < n; ++i) buffer.setSample (ch, i, 0.25f);
                    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 4, n);
                    p->processBlock (view, midi);
                    if (done >= resume)
                        for (int i = 0; i < n; ++i) output.push_back (view.getSample (0, i));
                    done += n;
                }
                return output;
            };
            const auto control = render (0, false), paused = render (4800, false), settled = render (0, true);
            double error = control.size() == paused.size() && control.size() == settled.size() && ! control.empty() ? 0.0 : 1.0;
            double remaining = 0.0;
            if (error == 0.0)
                for (size_t i = 0; i < control.size(); ++i)
                {
                    error = worseOf (error, std::abs (double (control[i]) - paused[i]));
                    remaining = worseOf (remaining, std::abs (double (control[i]) - settled[i]));
                }
            expectTrim (remaining > 0.01 && std::isfinite (remaining), "bypass fixture retains an unfinished trim ramp", remaining);
            expectTrim (error < 1.0e-6, "full bypass freezes the unfinished ramp until processing resumes", error);
        }
    }

    ++checks;
    if (changingTailProbe (&checks, &failures) != 0)
    {
        ++failures;
        std::puts ("FAIL changing-tail measurement integrity");
    }
    interruptedBypassChecks (checks, failures);
    std::printf ("%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL PROCESSOR CHECKS PASSED" : "CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
