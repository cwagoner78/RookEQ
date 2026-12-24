#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

#include "plugin/PluginProcessor.h"

namespace
{
using Buffer = juce::AudioBuffer<float>;
using rookeq::Shape;
using rookeq::Placement;
constexpr double tau = juce::MathConstants<double>::twoPi;

void require (bool ok, const char* what)
{
    if (! ok)
        throw std::runtime_error (what);
}

void expectNear (double actual, double target, double tolerance, const char* label)
{
    if (! (std::abs (actual - target) <= tolerance))
    {
        std::printf ("%s measured %.9g, expected %.9g +/- %.9g\n", label, actual, target, tolerance);
        throw std::runtime_error (label);
    }
}

struct Host
{
    std::unique_ptr<RookEQProcessor> processor = std::make_unique<RookEQProcessor>();
    int rate, latency = 0;
    juce::MidiBuffer midi;

    explicit Host (int sr) : rate (sr) {}

    int linearDelay() const { return rate > 120000 ? 17408 : rate > 60000 ? 8704 : 4352; }
    int colourDelay() const { return processor->state().getRawParameterValue ("saturationStyle")->load() > 0 ? 78 : 0; }

    void awaitMode (bool linear)
    {
        const int expected = (linear ? linearDelay() : 0) + colourDelay();
        for (int i = 0; i < 100 && processor->getLatencySamples() != expected; ++i)
        {
            juce::Thread::sleep (2);
            juce::Timer::callPendingTimersSynchronously();
        }
        require (processor->getLatencySamples() == expected, "Missing live latency change");
        latency = expected;
    }

    void set (const char* id, float value)
    {
        auto* p = processor->state().getParameter (id);
        if (p == nullptr)
            throw std::runtime_error (std::string ("Missing parameter ") + id);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        if (p == processor->state().getParameter ("linearPhase") && processor->getSampleRate() > 0)
            awaitMode (value > 0.5f);
    }

    void band (Shape shape, float gain, Placement placement = Placement::stereo)
    {
        set ("b1_on", 1);
        set ("b1_shape", float (int (shape)));
        set ("b1_freq", 1000);
        set ("b1_gain", gain);
        set ("b1_q", 1);
        set ("b1_slope", 24);
        set ("b1_place", float (int (placement)));
    }

    void dynamics (bool external)
    {
        set ("b1_dynon", 1);
        set ("b1_dynext", external ? 1.0f : 0.0f);
        set ("b1_dynthresh", -30);
        set ("b1_dynattack", 1);
        set ("b1_dynrelease", 10);
    }

    void prepare (bool linear, bool mono = false, bool sidechain = false)
    {
        set ("linearPhase", linear ? 1.0f : 0.0f);
        juce::AudioProcessor::BusesLayout layout;
        const auto channels = mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        layout.inputBuses.add (channels);
        layout.inputBuses.add (sidechain ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
        layout.outputBuses.add (channels);
        require (processor->setBusesLayout (layout), "Host bus layout");
        processor->setRateAndBufferSizeDetails (rate, 128);
        processor->prepareToPlay (rate, 128);
        latency = processor->getLatencySamples();
        require (latency == (linear ? linearDelay() : 0) + colourDelay(), "Host latency");
        const auto tail = processor->getTailLengthSeconds();
        require (std::isfinite (tail) && tail * rate >= latency - 1, "Reported tail shorter than latency");
    }

    void render (Buffer& b, bool ragged = true)
    {
        const std::array sizes { 0, 1, 17, 256, 2053, 7, 63, 512, 127, 19 };
        int pos = 0, block = 0;
        while (pos < b.getNumSamples())
        {
            const auto n = std::min (b.getNumSamples() - pos, ragged ? sizes[block++ % sizes.size()] : 128);
            Buffer view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, n);
            processor->processBlock (view, midi);
            require (processor->getLatencySamples() == latency, "Latency changed during processing");
            pos += n;
        }
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                require (std::isfinite (b.getSample (ch, i)), "Nonfinite output");
    }
};

void stateChecks()
{
    Host h (48000);
    auto& p = *h.processor;
    auto* mode = p.state().getParameter ("linearPhase");
    require (mode != nullptr && mode->getValue() == 0, "Default phase");
    h.band (Shape::bell, 6);
    p.markPresetReference ("Bell");
    mode->beginChangeGesture();
    h.set ("linearPhase", 1);
    mode->endChangeGesture();
    p.updatePresetModifiedState();
    require (p.presetModified(), "Phase marks preset modified");
    require (p.undo() && mode->getValue() == 0 && p.redo() && mode->getValue() == 1, "Phase undo and redo");
    juce::MemoryBlock data;
    p.getStateInformation (data);
    h.set ("linearPhase", 0);
    p.setStateInformation (data.getData(), int (data.getSize()));
    require (mode->getValue() == 1, "Phase session recall");
    p.selectComparisonSlot (RookEQProcessor::ComparisonSlot::b);
    require (mode->getValue() == 0, "Phase B recall");
    p.selectComparisonSlot (RookEQProcessor::ComparisonSlot::a);
    require (mode->getValue() == 1, "Phase A recall");

    auto legacy = p.state().copyState();
    auto child = legacy.getChildWithProperty ("id", "linearPhase");
    require (child.isValid(), "Phase parameter state");
    legacy.removeChild (child, nullptr);
    auto xml = legacy.createXml();
    require (xml != nullptr, "Legacy XML");
    juce::AudioProcessor::copyXmlToBinary (*xml, data);
    h.set ("b1_gain", 0);
    p.setStateInformation (data.getData(), int (data.getSize()));
    require (mode->getValue() == 0, "Legacy state resets phase");
    expectNear (p.state().getRawParameterValue ("b1_gain")->load(), 6, 0.01, "Legacy gain recall");
}

void saturationRecall()
{
    Host h (48000);
    auto& p = *h.processor;
    const auto matches = [&] (int style, int drive)
    {
        return p.state().getRawParameterValue ("saturationStyle")->load() == float (style)
            && p.state().getRawParameterValue ("saturationDrive")->load() == float (drive);
    };
    require (matches (0, 0) && p.getParameters().indexOf (p.state().getParameter ("linearPhase")) == 159,
             "Legacy parameter order or saturation defaults changed");
    h.prepare (false);
    auto legacy = p.state().copyState();
    for (auto id : { "saturationStyle", "saturationDrive" })
        legacy.removeChild (legacy.getChildWithProperty ("id", id), nullptr);
    juce::MemoryBlock data;
    p.markPresetReference ("Clean");
    h.set ("saturationStyle", 3);
    h.set ("saturationDrive", 12);
    p.updatePresetModifiedState();
    require (p.presetModified(), "Saturation marks the preset modified");
    p.getStateInformation (data);
    h.set ("saturationStyle", 1);
    p.setStateInformation (data.getData(), int (data.getSize()));
    require (matches (3, 12) && p.getLatencySamples() == 78, "Saturation session recall");
    p.selectComparisonSlot (RookEQProcessor::ComparisonSlot::b);
    require (matches (0, 0), "Clean B slot");
    p.selectComparisonSlot (RookEQProcessor::ComparisonSlot::a);
    require (matches (3, 12), "Saturated A slot");
    juce::AudioProcessor::copyXmlToBinary (*legacy.createXml(), data);
    p.setStateInformation (data.getData(), int (data.getSize()));
    require (matches (0, 0) && p.getLatencySamples() == 0, "Legacy state clears saturation");
}

void saturationSpectrum (int rate, int style, double hz)
{
    Host h (rate);
    h.set ("saturationStyle", float (style));
    h.set ("saturationDrive", 12);
    h.prepare (false, true);
    constexpr int n = 4096;
    const int bin = int (std::round (hz * n / rate)) | 1;
    const int start = rate / 2;
    Buffer b (1, start + n + 256);
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, float (3.9810717055 * std::sin (tau * bin * i / n)));
    h.render (b);
    std::array<float, 2 * n> bins {};
    std::copy_n (b.getReadPointer (0, start + h.latency), n, bins.data());
    juce::dsp::FFT (12).performFrequencyOnlyForwardTransform (bins.data(), true);
    double energy = 0;
    for (int i = 1; i <= 20000 * n / rate; ++i)
        if (i % bin != 0) energy += double (bins[i]) * bins[i];
    const double ratio = std::sqrt (energy) / bins[bin];
    require (bins[bin] > 100 && ratio < 1e-4, "Boosted saturation alias exceeds -80 dBc");
}

void saturationVoicing (int style)
{
    Host h (48000);
    h.set ("saturationStyle", float (style));
    h.prepare (false);
    constexpr int n = 8192, low = 10, mid = 171, high = 341;
    Buffer b (2, 2 * n + h.latency);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = tau * i / n;
        b.setSample (0, i, float (0.25118864 * std::sin (mid * t)));
        b.setSample (1, i, float (0.67 * std::sin (low * t) + 0.2 * std::sin (high * t)));
    }
    Host off (48000);
    off.prepare (false);
    auto reference = b;
    off.render (reference);
    auto clean = b;
    h.render (clean);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 2 * n; ++i)
            require (clean.getSample (c, i + h.latency) == reference.getSample (c, i), "Zero Drive differs from Off");

    h.set ("saturationDrive", 12);
    h.render (b);
    juce::dsp::FFT fft (13);
    std::array<float, 2 * n> bins {};
    std::copy_n (b.getReadPointer (0, n + h.latency), n, bins.data());
    fft.performFrequencyOnlyForwardTransform (bins.data(), true);
    const float second = bins[mid * 2] / bins[mid], third = bins[mid * 3] / bins[mid];
    require (bins[mid] > 0.125f * n && bins[mid] < 0.142f * n, "Excess midrange level change");
    if (style == 2)
        require (second > .004f && second < .007f && third < .004f, "Warm harmonic balance");
    else
        require (second < .0001f && (style == 1 ? third > .002f && third < .005f
                                                : third > .008f && third < .012f), "Round or Edge harmonic balance");

    std::copy_n (b.getReadPointer (1, n + h.latency), n, bins.data());
    fft.performFrequencyOnlyForwardTransform (bins.data(), true);
    double energy = 0;
    for (int offset : { -2, -1, 1, 2 })
    {
        const double sideband = bins[high + offset * low];
        energy += sideband * sideband;
    }
    require (bins[low] > .32f * n && bins[high] > .095f * n && std::sqrt (energy) / bins[high] < .02,
             "Bass masks or modulates the midrange");

    float previous = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 1) h.set ("saturationStyle", float (style % 3 + 1));
        const auto tone = [] (int i) { return float (.35 * std::sin (tau * 32 * i / n)); };
        for (int i = 0; i < n; ++i)
            b.setSample (0, i, tone (i));
        Buffer block (b.getArrayOfWritePointers(), 2, n);
        h.render (block);
        for (int i = 0; i < n; ++i)
        {
            const float colour = b.getSample (0, i) - tone (i - h.latency);
            if (pass == 1) require (std::abs (colour - previous) < .002f, "Click during a live style change");
            previous = colour;
        }
    }
}

void saturationTiming (int rate, bool linear)
{
    Host h (rate);
    h.set ("saturationStyle", 3);
    h.set ("saturationDrive", 12);
    h.prepare (linear);
    Buffer b (2, h.latency + 512);
    b.clear();
    b.setSample (0, 100, 0.8f);
    h.render (b);
    const int pos = 100 + h.latency;
    const float peak = b.getSample (0, pos);
    require (std::abs (peak - 0.8f) < 0.02f && peak == b.getMagnitude (0, 0, b.getNumSamples())
             && b.getMagnitude (1, 0, b.getNumSamples()) == 0, "Coloured impulse timing or leakage");
    h.set ("outgain", -6);
    h.processor->reset();
    b.clear();
    b.setSample (0, 100, 0.8f);
    h.render (b, false);
    expectNear (b.getSample (0, pos), peak * std::pow (10.0, -0.3), 1e-5, "Trim follows saturation");
    h.set ("bypass", 1);
    h.processor->reset();
    b.clear();
    b.setSample (1, 100, -0.8f);
    h.render (b);
    for (int i = 0; i < b.getNumSamples(); ++i)
        expectNear (b.getSample (1, i), i == pos ? -0.8 : 0, 1e-6, "Aligned dry bypass");
}

void saturationAfterSilence (bool enable)
{
    Host h (48000);
    h.set ("saturationStyle", enable ? 0.0f : 1.0f);
    h.prepare (false);
    Buffer quiet (2, 16384);
    quiet.clear();
    h.render (quiet);
    h.set ("saturationStyle", enable ? 1.0f : 0.0f);
    h.awaitMode (false);
    Buffer impulse (2, 256);
    impulse.clear();
    impulse.setSample (0, 0, 0.5f);
    h.render (impulse);
    for (int i = 0; i < impulse.getNumSamples(); ++i)
        expectNear (impulse.getSample (0, i), i == h.latency ? 0.5 : 0, 1e-6,
                    "first hit after silence must follow reported saturation latency");
}

void saturationSwitch()
{
    Host h (48000);
    h.prepare (false);
    Buffer b (2, 8192);
    for (int style : { 1, 3, 2, 0 })
    {
        h.set ("saturationStyle", float (style));
        h.set ("saturationDrive", 12);
        h.awaitMode (false);
        b.clear();
        b.setSample (0, 7000, 0.8f);
        h.render (b);
        const float peak = b.getSample (0, 7000 + h.latency);
        require (peak == b.getMagnitude (0, 0, b.getNumSamples())
                 && (style == 0 ? peak == 0.8f : peak > 0.8f && peak < 0.82f), "Live saturation timing");
    }
}

void flatAndBypass (int rate)
{
    Host h (rate);
    for (bool bypass : { false, true })
    for (bool linear : { false, true })
    {
        if (bypass)
        {
            h.set ("bypass", 1);
            h.set ("ingain", 6);
            h.set ("outgain", -12);
            h.band (Shape::lowCut, 0);
        }
        h.prepare (linear);
        const int d = h.latency;
        const int length = 2 * h.linearDelay() + 137;
        Buffer b (2, length);
        b.clear();
        b.setSample (0, 1, 0.5f);
        b.setSample (1, 129, -0.25f);
        h.render (b);
        for (int i = 0; i < length; ++i)
        {
            expectNear (b.getSample (0, i), i == d + 1 ? 0.5 : 0, 2e-6, "Left dry timing");
            expectNear (b.getSample (1, i), i == d + 129 ? -0.25 : 0, 2e-6, "Right dry timing");
        }
        b.clear();
        b.setSample (0, length - 1, 1);
        h.render (b);
        h.processor->reset();
        b.clear();
        h.render (b);
        expectNear (b.getMagnitude (0, length), 0, 1e-7, "Reset discarded delayed samples");
    }
    std::printf ("%d Hz: 0 / %d samples\n", rate, h.linearDelay());
}

void lateMuteRecall()
{
    Host saved (48000), restored (48000);
    saved.set ("outgain", -72);
    juce::MemoryBlock state;
    saved.processor->getStateInformation (state);
    restored.prepare (false);
    restored.processor->setStateInformation (state.getData(), int (state.getSize()));
    Buffer impulse (2, 128);
    impulse.clear();
    impulse.setSample (0, 0, 1.0f);
    restored.render (impulse);
    expectNear (impulse.getMagnitude (0, 0, 128), 0, 1e-7, "mute recalled after prepare must start silent");
}

void resetAfterRecall()
{
    Host early (48000), late (48000);
    early.band (Shape::lowCut, 0);
    early.prepare (false);
    juce::MemoryBlock state;
    early.processor->getStateInformation (state);
    late.prepare (false);
    late.processor->setStateInformation (state.getData(), int (state.getSize()));
    late.processor->reset();
    Buffer x (2, 256);
    x.clear();
    x.setSample (0, 0, 1);
    auto y = x;
    early.render (x);
    late.render (y);
    for (int i = 0; i < x.getNumSamples(); ++i)
        expectNear (x.getSample (0, i), y.getSample (0, i), 1e-6, "reset must retain a late-recalled filter");
}

void lateRecall()
{
    Host early (48000), late (48000);
    early.band (Shape::lowCut, 0);
    early.prepare (true);
    juce::MemoryBlock state;
    early.processor->getStateInformation (state);
    late.prepare (false);
    Buffer silence (2, 128);
    silence.clear();
    late.render (silence);
    late.processor->setStateInformation (state.getData(), int (state.getSize()));
    require (late.processor->getLatencySamples() == early.latency, "Late recall must update latency before audio");
    late.latency = early.latency;
    Buffer x (2, 3 * early.latency);
    x.clear();
    x.setSample (0, 1024, 1);
    auto y = x;
    early.render (x);
    late.render (y);
    for (int i = 0; i < x.getNumSamples(); ++i)
        expectNear (x.getSample (0, i), y.getSample (0, i), 1e-6, "Late recall starts in the wrong mode");
}

void isolatedNonfinite()
{
    Host h (48000);
    h.prepare (true);
    Buffer b (2, h.latency * 4);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        b.setSample (0, i, 0.25f);
        b.setSample (1, i, -0.125f);
    }
    b.setSample (0, h.latency, std::numeric_limits<float>::quiet_NaN());
    h.render (b);
    for (int i = h.latency; i < b.getNumSamples(); ++i)
    {
        expectNear (b.getSample (0, i), i == 2 * h.latency ? 0 : 0.25, 1e-5, "Invalid sample spread");
        expectNear (b.getSample (1, i), -0.125, 1e-5, "Invalid sample corrupted opposite channel");
    }
}

void hostBypass (bool linear, bool saturated)
{
    Host h (48000);
    h.band (Shape::bell, 12);
    h.set ("ingain", -10);
    if (saturated) h.set ("saturationStyle", 2);
    h.prepare (linear);
    Buffer b (2, 2 * h.latency);
    b.clear();
    b.setSample (0, 5, 0.5f);
    h.processor->processBlockBypassed (b, h.midi);
    for (int i = 0; i < b.getNumSamples(); ++i)
        expectNear (b.getSample (0, i), i == h.latency + 5 ? 0.5 : 0, 1e-6, "Host bypass timing");
}

void interruptedBypass()
{
    Host h (48000);
    h.prepare (true);
    const int n = h.latency + 1409;
    const auto input = [] (int i) { return i < 0 ? 0.0f : float (0.4 * std::sin (0.1217 * i)); };
    int start = 0;
    bool bypass = false;
    for (int end : { n, 2 * n, 2 * n + 231, 2 * n + 247, 4 * n })
    {
        h.set ("bypass", bypass ? 1.0f : 0.0f);
        Buffer b (2, end - start);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            b.setSample (0, i, input (start + i));
            b.setSample (1, i, -input (start + i));
        }
        h.render (b);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto expected = input (start + i - h.latency);
            expectNear (b.getSample (0, i), expected, 1e-5, "Bypass continuity left");
            expectNear (b.getSample (1, i), -expected, 1e-5, "Bypass continuity right");
        }
        start = end;
        bypass = ! bypass;
    }
}

void impulse (int rate, Placement placement)
{
    Host h (rate);
    h.band (Shape::bell, 6, placement);
    const bool mono = placement == Placement::stereo;
    h.prepare (true, mono);
    const int d = h.latency;
    const int hit = d + 137;
    const int centre = hit + d;
    const int radius = d + 64;
    const double w = tau * 1000 / rate;
    const float sign = placement == Placement::side ? -1.0f : 1.0f;
    Buffer b (mono ? 1 : 2, centre + radius + 1);
    b.clear();
    b.setSample (0, hit, 0.5f);
    if (! mono)
        b.setSample (1, hit, 0.5f * sign);
    auto regularBlocks = b;
    h.render (b);
    h.processor->reset();
    h.render (regularBlocks, false);
    std::complex<double> response {};
    double asymmetry = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double value = b.getSample (0, i);
        expectNear (regularBlocks.getSample (0, i), value, 1e-5, "Ragged impulse");
        if (! mono)
            expectNear (b.getSample (1, i), value * sign, 1e-6, "Mid/Side leakage");
        response += 2 * value * std::polar (1.0, w * (centre - i));
        if (i > centre)
            asymmetry = std::max (asymmetry, std::abs (value - b.getSample (0, 2 * centre - i)));
    }
    expectNear (asymmetry, 0, 1e-4, "FIR symmetry at advertised latency");
    expectNear (response.imag(), 0, 0.001, "Residual phase at 1 kHz");
    expectNear (response.real(), std::pow (10.0, 6.0 / 20), 0.025, "Linear bell gain");

    if (! mono)
    {
        h.processor->reset();
        b.clear();
        b.setSample (0, hit, 0.5f);
        b.setSample (1, hit, -0.5f * sign);
        h.render (b);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float expected = i == centre ? 0.5f : 0.0f;
            expectNear (b.getSample (0, i), expected, 1e-5, "Unselected component left");
            expectNear (b.getSample (1, i), -sign * expected, 1e-5, "Unselected component right");
        }
    }
}

void bassNotch (int rate, float q)
{
    Host h (rate);
    h.band (Shape::notch, 0, Placement::mid);
    h.set ("b1_freq", 60);
    h.set ("b1_q", q);
    h.prepare (true);
    const int d = h.latency;
    Buffer b (2, 4 * d);
    b.clear();
    b.setSample (0, d, 1);
    h.render (b);
    double peak = 0;
    for (const double f : { 20., 40., 60., 80., 100., 150. })
    {
        std::complex<double> mid {}, side {};
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto z = std::polar (1.0, tau * f * (2 * d - i) / rate);
            mid += double (b.getSample (0, i) + b.getSample (1, i)) * z;
            side += double (b.getSample (0, i) - b.getSample (1, i)) * z;
        }
        expectNear (std::abs (side), 1, 0.0001, "Notch leaked into Side");
        expectNear (mid.imag(), 0, 0.0001, "Notch broke symmetry");
        if (f == 60)
        {
            std::printf ("%d Hz: 60 Hz Q%.0f notch %.1f dB\n", rate, q,
                         20 * std::log10 (std::max (std::abs (mid), 1e-12)));
            require (std::abs (mid) < 0.001, "Missed notch centre");
        }
        else
        {
            require (mid.real() > 0.86, "Notch too broad");
            peak = std::max (peak, std::abs (mid));
        }
    }
    require (peak < 1.06, "Notch overshoot");
}

double level (const Buffer& b, int start, int samples, double amplitude)
{
    double power = 0;
    for (int i = start; i < start + samples; ++i)
    {
        const double v = b.getSample (0, i);
        power += v * v;
    }
    return 10 * std::log10 ((2 * power) / (samples * amplitude * amplitude));
}

void dynamics (int rate, Shape shape, bool external)
{
    Host h (rate);
    h.band (shape, -12);
    h.dynamics (external);
    h.prepare (true, false, true);
    const int period = rate / 4, length = 3 * period + h.latency;
    const double hz = shape == Shape::lowShelf ? 200 : shape == Shape::bell ? 1000 : 5000;
    const auto key = [&] (int i)
    {
        const bool active = i >= period && i < 2 * period;
        return float (std::sin (tau * hz * i / rate) * (active ? 0.6 : 0.001));
    };
    Buffer b (4, length);
    for (int i = 0; i < length; ++i)
    {
        const float sample = external ? float (0.001 * std::sin (tau * hz * i / rate)) : key (i);
        b.setSample (0, i, sample);
        b.setSample (1, i, sample);
        b.setSample (2, i, external ? key (i) : 0.0f);
        b.setSample (3, i, 0.0f);
    }
    h.render (b);
    for (int i = 0; i < length; ++i)
    {
        expectNear (b.getSample (2, i), external ? key (i) : 0.0f, 0, "Sidechain changed");
        expectNear (b.getSample (3, i), 0, 0, "Sidechain leakage");
        expectNear (b.getSample (1, i), b.getSample (0, i), 1e-6, "Stereo imbalance");
    }
    const int window = rate / 20;
    const int start = h.latency + period - 2 * window;
    const double quiet = level (b, start, window, 0.001);
    const double active = level (b, start + period, window, external ? 0.001 : 0.6);
    const double released = level (b, start + 2 * period, window, 0.001);
    std::printf ("%d Hz dynamics %d %s: %.2f / %.2f / %.2f dB\n", rate, int (shape),
                 external ? "external" : "internal", quiet, active, released);
    expectNear (quiet, 0, 0.25, "Quiet dynamic band");
    expectNear (released, 0, 0.25, "Dynamic release");
    require (active > -13 && active < (shape == Shape::tiltShelf ? -2.5 : -6), "Missing dynamic attenuation");
    if (external && shape == Shape::bell)
    {
        const int onset = h.latency + period;
        expectNear (level (b, onset - rate / 25, rate / 50, 0.001), 0, 0.25, "Premature gain reduction");
        require (level (b, onset + rate / 50, rate / 50, 0.001) < -5, "Late sidechain attack");
    }
}

void disableDynamics (bool linear)
{
    Host h (48000);
    h.band (Shape::bell, -12);
    h.dynamics (false);
    h.prepare (linear);
    Buffer input (2, 24000);
    for (int i = 0; i < input.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            input.setSample (ch, i, float (0.005 * std::sin (tau * i / 48)));
    for (const bool on : { true, false, true })
    {
        h.set ("b1_dynon", on ? 1.0f : 0.0f);
        auto audio = input;
        h.render (audio);
        expectNear (level (audio, 19200, 4800, 0.005), on ? 0.0 : -12.0, 0.1,
                    "Dynamics toggle restores static gain");
    }
}

void idleSwitch()
{
    Host h (48000);
    h.prepare (false);
    Buffer silent (2, 64);
    silent.clear();
    h.render (silent);
    for (bool linear : { true, false })
    {
        juce::Timer::callPendingTimersSynchronously();
        juce::Thread::sleep (120);
        juce::Timer::callPendingTimersSynchronously();
        h.set ("linearPhase", linear ? 1.0f : 0.0f);
        Buffer b (2, h.linearDelay() * 2);
        b.clear();
        b.setSample (0, 0, 0.5f);
        h.render (b);
        for (int i = 0; i < b.getNumSamples(); ++i)
            expectNear (b.getSample (0, i), i == h.latency ? 0.5 : 0, 1e-6, "Idle switch duplicated first hit");
    }
}

void independentChannels()
{
    Host h (48000);
    h.prepare (false);
    const int d = h.linearDelay();
    Buffer b (2, 6 * d);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        b.setSample (0, i, float (0.25 * std::sin (tau * 34 * i / d)));
        b.setSample (1, i, float (0.25 * std::sin (tau * 25.5 * i / d)));
    }
    const auto run = [&] (int start, int length)
    {
        Buffer segment (b.getArrayOfWritePointers(), 2, start, length);
        h.render (segment);
    };
    run (0, 64);
    h.processor->state().getParameter ("linearPhase")->setValueNotifyingHost (1);
    run (64, d - 64);
    juce::Thread::sleep (20);
    juce::Timer::callPendingTimersSynchronously();
    require (h.processor->getLatencySamples() == 0, "Switched before collecting enough history");
    run (d, d);
    h.awaitMode (true);
    run (2 * d, 2 * d);
    h.set ("linearPhase", 0);
    run (4 * d, 2 * d);
    for (int i = 0; i < b.getNumSamples(); ++i)
        expectNear (b.getSample (0, i), 0.25 * std::sin (tau * 34 * i / d), 1e-6, "In-phase channel changed");
    Buffer right (b.getArrayOfWritePointers() + 1, 1, b.getNumSamples());
    for (int i = 0; i + 171 <= b.getNumSamples(); ++i)
        require (std::abs (level (right, i, 171, 0.25)) < 2, "Opposite channel lost level");
}

void monoSwitch()
{
    Host h (48000);
    h.band (Shape::lowCut, 0);
    h.set ("b1_freq", 375);
    h.prepare (false, true);
    const int d = h.linearDelay();
    Buffer b (1, 6 * d);
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, float (0.25 * std::sin (tau * i / 128)));
    for (int j = 0; j < 6; ++j)
    {
        if (j == 1)
            h.processor->state().getParameter ("linearPhase")->setValueNotifyingHost (1);
        if (j == 2)
            h.awaitMode (true);
        if (j == 4)
            h.set ("linearPhase", 0);
        Buffer segment (b.getArrayOfWritePointers(), 1, j * d, d);
        h.render (segment);
    }
    for (int i = d; i + 128 <= b.getNumSamples(); ++i)
        require (std::abs (level (b, i, 128, 0.25 * std::sqrt (0.5))) < 2, "Mono switch cancelled");
}

void oppositeTimelines (int rate, double cycles)
{
    Host h (rate);
    h.prepare (false);
    const int delay = h.linearDelay();
    const int segment = 3 * delay;
    const double omega = tau * cycles / delay;
    const int cycle = int (std::lround (delay / cycles));
    const int attack = int (std::ceil (rate * 0.012));
    const int release = 5 * attack;
    const auto input = [=] (int i) { return float (0.25 * std::sin (omega * i + 0.347)); };
    Buffer b (2, 4 * segment);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        b.setSample (0, i, input (i));
        b.setSample (1, i, -input (i));
    }
    const auto run = [&] (int pos, int n)
    {
        Buffer part (b.getArrayOfWritePointers(), 2, pos, n);
        h.render (part);
    };
    run (0, segment - delay);
    auto* mode = h.processor->state().getParameter ("linearPhase");
    mode->setValueNotifyingHost (1);
    run (segment - delay, delay);
    h.awaitMode (true);
    run (segment, segment);
    h.set ("linearPhase", 0);
    run (2 * segment, segment);
    mode->setValueNotifyingHost (1);
    run (3 * segment, delay);
    h.awaitMode (true);
    const int start = 3 * segment + delay;
    run (start, attack / 3);
    h.set ("linearPhase", 0);
    run (start + attack / 3, 2 * delay - attack / 3);

    double peakStep = 0, worst = 0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto actual = b.getSample (0, i);
        expectNear (actual, -b.getSample (1, i), 1e-6, "Stereo phase switch diverged");
        if (i < segment || (i >= 2 * segment + release && i < start) || i >= start + 4 * (attack / 3))
            expectNear (actual, input (i), 1e-6, "Direct endpoint is delayed");
        if (i >= segment + attack && i < 2 * segment)
            expectNear (actual, input (i - delay), 1e-6, "Linear endpoint has stale history");
        if (i > 0)
            peakStep = std::max (peakStep, std::abs (double (actual - b.getSample (0, i - 1))));
        if (i + cycle <= b.getNumSamples())
            worst = std::max (worst, std::abs (level (b, i, cycle, 0.25)));
    }
    std::printf ("%d Hz opposite timelines %.2f Hz: max cycle error %.3f dB, peak step %.6f\n",
                 rate, rate * cycles / delay, worst, peakStep);
    require (worst < 3.0 && peakStep < 0.03, "Opposite timelines cancelled or clicked");
}

void switchOff (int rate, double cycles, int shiftAfter)
{
    Host h (rate);
    h.prepare (true);
    const int d = h.latency, start = 2 * d;
    const double omega = tau * cycles / d;
    const auto tone = [=] (int i) { return std::polar (0.25, i * omega + 0.347); };
    Buffer b (2, start + d);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto x = tone (shiftAfter >= 0 && i >= start + shiftAfter ? i - d : i);
        b.setSample (0, i, float (x.real()));
        b.setSample (1, i, float (x.imag()));
    }
    Buffer lead (b.getArrayOfWritePointers(), 2, 0, start);
    h.render (lead);
    h.set ("linearPhase", 0);
    Buffer release (b.getArrayOfWritePointers(), 2, start, d);
    h.render (release);

    double pitch = 0, envelope = 0, error = 0;
    auto previous = tone (start - 1 - d);
    for (int i = start; i < b.getNumSamples(); ++i)
    {
        const std::complex<double> y { b.getSample (0, i), b.getSample (1, i) };
        const auto delta = std::arg (y * std::conj (previous)) - omega;
        pitch = std::max (pitch, std::abs (delta) * rate / tau);
        envelope = std::max (envelope, std::abs (4 * std::abs (y) - 1));
        if (shiftAfter >= 0 || i >= start + int (0.060 * rate))
            error = std::max (error, std::abs (y - tone (shiftAfter >= 0 ? i - d : i)));
        previous = y;
    }
    std::printf ("%d Hz release %.2f Hz shift after %d: peak shift %.2f Hz, envelope %.4f, error %.6g\n",
                 rate, rate * cycles / d, shiftAfter, pitch, envelope, error);
    require (error < 1e-6, "Switch off changed aligned audio or retained delay");
    require (pitch < 25 && envelope < 0.01, "Switch off disturbed sustained bass");
}

void switchOffHits (int rate)
{
    Host h (rate);
    h.prepare (true);
    const int d = h.latency;
    Buffer b (2, 2 * d);
    b.clear();
    h.render (b);
    h.set ("linearPhase", 0);
    b.setSample (1, 0, 0.5f);
    h.render (b);
    for (int i = 0; i < b.getNumSamples(); ++i)
        expectNear (b.getSample (1, i), i == 0 ? 0.5 : 0, 1e-6, "First live transient after silence");

    Host shifted (rate);
    shifted.prepare (true);
    const auto hit = [=] (int i)
    {
        const double t = double (i % (rate / 50)) / rate;
        return float (0.6 * std::exp (-240 * t) * std::cos (tau * (120 - 1800 * t) * t));
    };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        b.setSample (0, i, hit (i));
        b.setSample (1, i, 0);
    }
    shifted.render (b);
    shifted.set ("linearPhase", 0);
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, hit (i + d + (i < 512 ? d : 0)));
    shifted.render (b, false);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        expectNear (b.getSample (0, i), hit (i + d), 1e-6, "Replayed or missing transient");
        expectNear (b.getSample (1, i), 0, 1e-6, "Switch off leaked across channels");
    }
}

void liveBypass (int rate)
{
    Host h (rate);
    h.band (Shape::lowCut, 0);
    h.set ("ingain", 6);
    h.set ("bypass", 1);
    h.prepare (false);
    const int d = h.linearDelay();
    for (bool linear : { false, true, false, true, false })
    {
        h.set ("linearPhase", linear ? 1.0f : 0.0f);
        Buffer b (2, 4 * d);
        b.clear();
        b.setSample (1, 2 * d + 17, 0.25f);
        h.render (b);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            expectNear (b.getSample (0, i), 0, 1e-6, "Bypass leaked across channels");
            expectNear (b.getSample (1, i), i == 2 * d + 17 + h.latency ? 0.25 : 0, 1e-6, "Live bypass latency");
        }
    }
}

void switches (int rate, bool dynamic)
{
    Host h (rate);
    h.band (Shape::lowCut, 0);
    if (dynamic)
    {
        h.set ("b2_on", 1);
        h.set ("b2_shape", float (int (Shape::bell)));
        h.set ("b2_freq", 1000);
        h.set ("b2_gain", -6);
        h.set ("b2_q", 1);
        h.set ("b2_dynon", 1);
        h.set ("b2_dynthresh", -30);
        h.set ("b2_dynattack", 1);
    }
    h.prepare (false);
    const int n = h.linearDelay() + rate / 4;
    const int cycle = int (std::lround (rate / 1000.0));
    const double w = tau * 1000 / rate;
    Buffer b (2, 4 * n);
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            b.setSample (ch, i, float (0.4 * std::sin (w * i)));
    const std::array stops { n, 2 * n, 3 * n, 3 * n + 53, 3 * n + 54, 3 * n + 511, 4 * n };
    int pos = 0;
    bool target = false;
    for (int end : stops)
    {
        h.set ("linearPhase", target ? 1.0f : 0.0f);
        if (! target && (end == n || end == 3 * n))
        {
            Buffer lead (b.getArrayOfWritePointers(), 2, pos, end - pos - h.linearDelay());
            h.render (lead);
            pos = end - h.linearDelay();
            h.processor->state().getParameter ("linearPhase")->setValueNotifyingHost (1);
        }
        Buffer span (b.getArrayOfWritePointers(), 2, pos, end - pos);
        h.render (span);
        pos = end;
        target = ! target;
    }
    const auto projection = [&] (int end, int delay = 0)
    {
        double sum = 0;
        for (int i = end - rate / 20; i < end; ++i)
            sum += b.getSample (0, i) * std::sin (w * (i - delay));
        return 2 * sum / (0.4 * (rate / 20));
    };
    const double regular = projection (n), linear = projection (2 * n, h.linearDelay());
    require (regular < -0.25 && linear > 0.25, "Expected phase inversion at the 24 dB/oct corner");
    if (dynamic)
        require (regular > -0.55, "Dynamic cut inactive during switch");
    else
        expectNear (regular, -std::sqrt (0.5), 0.01, "24 dB/oct corner gain");
    expectNear (linear, -regular, 0.03, "Mode gain mismatch");
    expectNear (projection (3 * n), regular, 0.03, "Return to regular EQ");
    expectNear (projection (4 * n), regular, 0.03, "Repeated mode reversal");

    double worst = 0, peakStep = 0;
    for (int i = n - cycle; i <= 4 * n - cycle; ++i)
    {
        double gain = level (b, i, cycle, -0.4 * regular);
        require (std::isfinite (gain), "Muted transition");
        worst = std::max (worst, std::abs (gain));
        peakStep = std::max (peakStep, std::abs (double (b.getSample (0, i)) - b.getSample (0, i - 1)));
    }
    std::printf ("%d Hz %s switch: max cycle error %.4f dB, peak step %.6f\n", rate,
                 dynamic ? "dynamic" : "static", worst, peakStep);
    require (worst < 2.0 && peakStep < 0.10, "Switch discontinuity");
}

Buffer monitoring (bool detector, bool saturated = false)
{
    Host h (48000);
    h.band (Shape::bell, 0);
    if (detector)
        h.dynamics (true);
    if (saturated)
    {
        h.set ("saturationStyle", 3);
        h.set ("saturationDrive", 12);
    }
    h.prepare (true, false, true);
    if (detector)
        h.processor->auditionBand.store (0);
    else
        h.processor->listenBand.store (0);
    const int hit = h.latency + 2400;
    const int expected = hit + h.latency;
    Buffer b (4, expected + 1024);
    b.clear();
    b.setSample (detector ? 2 : 0, hit, 1.0f);
    h.render (b);
    expectNear (b.getMagnitude (0, 0, expected), 0, 1e-5, "Monitor ahead of compensated timeline");
    require (b.getMagnitude (0, expected, 16) > 0.02f, "Monitor missing at compensated position");
    Buffer result (2, 1024);
    for (int ch = 0; ch < 2; ++ch) result.copyFrom (ch, 0, b, ch, expected, 1024);
    return result;
}
}

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    juce::ScopedJuceInitialiser_GUI juceInit;
    int checks = 0, failures = 0;
    const auto check = [&] (const char* label, auto run)
    {
        ++checks;
        try
        {
            run();
        }
        catch (const std::exception& e)
        {
            ++failures;
            std::printf ("FAIL %s: %s\n", label, e.what());
        }
    };
    check ("state", stateChecks);
    check ("saturation recall", saturationRecall);
    check ("live saturation", saturationSwitch);
    check ("activate saturation after silence", [] { saturationAfterSilence (true); });
    check ("deactivate saturation after silence", [] { saturationAfterSilence (false); });
    check ("late mute recall", lateMuteRecall);
    check ("reset after recall", resetAfterRecall);
    for (int style : { 1, 2, 3 })
        check ("saturation voicing", [=] { saturationVoicing (style); });
    check ("late recall", lateRecall);
    check ("idle switch", idleSwitch);
    check ("independent channels", independentChannels);
    check ("mono switching", monoSwitch);
    check ("nonfinite isolation", isolatedNonfinite);
    check ("host bypass", [] { hostBypass (true, false); });
    for (bool linear : { false, true })
        check ("saturated host bypass", [=] { hostBypass (linear, true); });
    check ("interrupted bypass", interruptedBypass);
    check ("regular dynamics toggle", [] { disableDynamics (false); });
    check ("linear dynamics toggle", [] { disableDynamics (true); });
    for (int rate : { 44100, 48000, 96000 })
    {
        std::printf ("Checking %d Hz\n", rate);
        check ("latency", [=] { flatAndBypass (rate); });
        for (int style : { 1, 2, 3 })
            for (double hz : { 5000.0, 19000.0 })
                check ("saturation spectrum", [=] { saturationSpectrum (rate, style, hz); });
        for (bool linear : { false, true })
            check ("saturation timing", [=] { saturationTiming (rate, linear); });
        check ("live bypass", [=] { liveBypass (rate); });
        check ("switch off hits", [=] { switchOffHits (rate); });
        for (double cycles : { 4.5, 8.5, 25.5 })
            for (int shiftAfter : { -1, 0, 512 })
                check ("switch off", [=] { switchOff (rate, cycles, shiftAfter); });
        for (double cycles : { 8.5, 25.5 })
            check ("opposite timelines", [=] { oppositeTimelines (rate, cycles); });
        for (float q : { 8.0f, 40.0f })
            check ("bass notch", [=] { bassNotch (rate, q); });
        for (const auto placement : { Placement::stereo, Placement::mid, Placement::side })
            check ("impulse", [=] { impulse (rate, placement); });
        for (bool enabled : { false, true })
        {
            check ("switch", [=] { switches (rate, enabled); });
            check ("bell dynamics", [=] { dynamics (rate, Shape::bell, enabled); });
        }
    }
    for (const auto shape : { Shape::lowShelf, Shape::highShelf, Shape::tiltShelf })
        for (bool external : { false, true })
            check ("shelf dynamics", [=] { dynamics (48000, shape, external); });
    check ("band listen", [] { monitoring (false); });
    check ("detector audition", [] { monitoring (true); });
    for (bool detector : { false, true })
        check ("clean monitors", [=]
        {
            const auto clean = monitoring (detector);
            const auto coloured = monitoring (detector, true);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 1024; ++i)
                    expectNear (coloured.getSample (ch, i), clean.getSample (ch, i), 1e-6, "Monitor was saturated");
        });
    std::printf ("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
