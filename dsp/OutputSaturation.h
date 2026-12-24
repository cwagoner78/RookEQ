#pragma once

#include "PhaseSwitch.h"
#include <array>
#include <cmath>
#include <numbers>

namespace rookeq
{
class OutputSaturation
{
    using Pair = std::array<float, 2>;
    using Block = std::array<float, 64>;

    // Symmetric odd taps of a Kaiser half-band FIR, beta 9, unity DC gain.
    template <int N>
    struct HalfBand
    {
        static constexpr int length = 2 * N;
        std::array<float, 4 * N> input {}, odd {};
        std::array<float, N> even {};
        int up = 0, down = 0;

        static float interpolate (const float* samples, const float* taps) noexcept
        {
            float sum = 0;
            for (int k = 0; k < N; ++k)
                sum += taps[k] * (samples[k] + samples[length - 1 - k]);
            return sum;
        }

        void expand (Block& x, int stride, const float* taps) noexcept
        {
            for (int k = 0; k < 64; k += stride)
            {
                input[up] = input[up + length] = x[k];
                x[k] = input[up + N];
                x[k + stride / 2] = interpolate (input.data() + up, taps);
                up = up == 0 ? length - 1 : up - 1;
            }
        }

        void reduce (Block& x, int stride, const float* taps) noexcept
        {
            for (int k = 0; k < 64; k += stride)
            {
                const float sum = interpolate (odd.data() + down, taps);
                const int centre = down % N;
                const float middle = even[centre];
                even[centre] = x[k];
                x[k] = (middle + sum) * 0.5f;
                down = down == 0 ? length - 1 : down - 1;
                odd[down] = odd[down + length] = x[k + stride / 2];
            }
        }
    };

    struct SoftClip
    {
        std::array<float, 4098> table {};

        SoftClip()
        {
            for (int i = 0; i < int (table.size()); ++i)
                table[i] = float (std::tanh (i / 256.0));
        }

        float operator() (float x) const noexcept
        {
            const float index = std::min (std::abs (x) * 256.0f, 4096.0f);
            const int i = int (index);
            return std::copysign (table[i] + (index - float (i)) * (table[i + 1] - table[i]), x);
        }
    };

    static const SoftClip& preparedCurve()
    {
        static const SoftClip data;
        return data;
    }

    struct Pole
    {
        static float coefficient (double hz, double rate) noexcept
        {
            const double g = std::tan (std::numbers::pi * std::min (hz / rate, 0.45));
            return float (g / (1 + g));
        }

        float low (float x, float k) noexcept
        {
            const float v = k * (x - state);
            const float y = state + v;
            state = y + v;
            return y;
        }

        float state = 0;
    };

    struct Voice
    {
        float highPass, lowPass, slope, body, even;

        void approach (const Voice& to, float steps) noexcept
        {
            highPass += (to.highPass - highPass) / steps;
            lowPass += (to.lowPass - lowPass) / steps;
            slope += (to.slope - slope) / steps;
            body += (to.body - body) / steps;
            even += (to.even - even) / steps;
        }
    };

    struct Channel
    {
        HalfBand<32> first;
        HalfBand<8> second, third;
        HalfBand<6> fourth;
        HalfBand<3> fifth;
        HalfBand<2> sixth;
        Pole bass, treble, dc, fizz;

        float process (float sample, const OutputSaturation& stage) noexcept
        {
            static constexpr float a[] {
                -1.601887542e-5f, 3.733671937e-5f, -7.203153955e-5f, .000125061102f,
                -.00020246184f, .000311448665f, -.000460508018f, .000659485192f,
                -.000919669131f, .00125388089f, -.00167657597f, .00220397615f,
                -.00285425383f, .00364780261f, -.00460764260f, .00576003217f,
                -.00713539267f, .00876970857f, -.0107066586f, .0130008917f,
                -.0157231443f, .0189684197f, -.0228694708f, .0276199313f,
                -.0335160634f, .0410371281f, -.0510134689f, .0650186744f,
                -.0864338777f, .124066031f, -.2102385f, .63596593f
            };
            static constexpr float b[] { -.000210900152f, .00152151323f, -.00581265996f, .0164211537f,
                                          -.0387881137f, .0833048015f, -.182574872f, .626139077f };
            static constexpr float c[] { -.000423694455f, .00416594952f, -.0186903777f, .0589967169f, -.162126235f, .618077641f };
            static constexpr float d[] { .00310090028f, -.0684470896f, .565346189f };
            static constexpr float e[] { -.0131866991f, .513186699f };

            Block x;
            const float input = std::isfinite (sample) ? std::clamp (sample, -1e12f, 1e12f) : 0.0f;
            const float high = input - bass.low (input, stage.voice.highPass);
            x[0] = treble.low (high, stage.voice.lowPass);
            first.expand (x, 64, a);
            second.expand (x, 32, b);
            third.expand (x, 16, b);
            fourth.expand (x, 8, c);
            fifth.expand (x, 4, d);
            sixth.expand (x, 2, e);
            stage.shape (x);
            sixth.reduce (x, 2, e);
            fifth.reduce (x, 4, d);
            fourth.reduce (x, 8, c);
            third.reduce (x, 16, b);
            second.reduce (x, 32, b);
            first.reduce (x, 64, a);
            return fizz.low (x[0] - dc.low (x[0], stage.dcCut), stage.topCut);
        }
    };

public:
    static constexpr int latency = 78;

    struct Mix
    {
        float left = 0, right = 0, wet = 1;
        Pair raw {};
    };

private:
    struct Lane
    {
        explicit Lane (double rate) : switches { PhaseSwitch (rate), PhaseSwitch (rate) } {}

        void reset (bool on) noexcept
        {
            for (auto& sw : switches) sw.reset (on);
            channels = {};
            primed = false;
            cursor = 0;
            filled = on ? latency : 0;
        }

        Pair process (const OutputSaturation& stage, const Mix& mix, Pair delta, bool stereo) noexcept
        {
            const float drive = stage.current / 12.0f;
            const float blend = mix.wet * 0.25f * drive * (2.0f - drive);
            if (! primed)
            {
                delay.fill ({ {}, blend });
                primed = true;
            }
            const auto old = delay[cursor];
            Pair result { mix.left, mix.right };
            for (int c = 0; c < (stereo ? 2 : 1); ++c)
            {
                const float coloured = channels[c].process (mix.raw[c] + delta[c], stage);
                const float clean = result[c] + mix.wet * delta[c];
                const float aligned = old.clean[c] + old.blend * coloured;
                delay[cursor].clean[c] = clean;
                result[c] = switches[c].process (clean, aligned, stage.enabled && filled >= latency);
            }
            delay[cursor].blend = blend;
            if (++cursor == latency) cursor = 0;
            filled = std::min (latency, filled + 1);
            return result;
        }

        std::array<PhaseSwitch, 2> switches;
        std::array<Channel, 2> channels;
        struct Frame { Pair clean; float blend; };
        std::array<Frame, latency> delay {};
        int cursor = 0, filled = 0;
        bool primed = false;
    };

public:
    explicit OutputSaturation (double rate)
        : direct (rate), linear (rate), soft (preparedCurve()),
          smoothing (std::max (1, int (rate * .015))),
          dcCut (Pole::coefficient (35, rate)), topCut (Pole::coefficient (7000, rate)),
          voices {{
              { Pole::coefficient (100, rate), Pole::coefficient (2600, rate), 0.85f, .125f, 0 },
              { Pole::coefficient (130, rate), Pole::coefficient (1100, rate), 1.00f, .115f, .031f },
              { Pole::coefficient (260, rate), Pole::coefficient (3600, rate), 1.65f, .092f, 0 }
          }} {}

    void configure (int style, float drive, bool on, bool reset) noexcept
    {
        enabled = on;
        if (! on && (reset || ! active || direct.switches[0].isDirect()))
        {
            active = false;
            return;
        }
        style = style == 0 ? std::max (selected, 1) : std::clamp (style, 1, 3);
        drive = std::isfinite (drive) ? std::clamp (drive, 0.0f, 12.0f) : 0.0f;
        const bool start = ! active || reset;
        active = true;
        if (start || style != selected)
        {
            selected = style;
            remaining = smoothing;
        }
        if (start)
        {
            direct.reset (on && reset);
            linear.reset (on && reset);
            voice = voices[selected - 1];
            current = drive;
            remaining = driveRemaining = 0;
        }
        if (drive != goal || start)
        {
            goal = drive;
            driveRemaining = start ? 0 : smoothing;
        }
    }

    bool running() const noexcept { return active; }
    void restartLinear() noexcept { if (active) linear.reset (enabled); }

    void process (Pair& regular, Pair& delayed, const Mix& now, const Mix& prior,
                  Pair correction, bool stereo, bool useLinear) noexcept
    {
        if (remaining > 0)
        {
            voice.approach (voices[selected - 1], float (remaining));
            --remaining;
        }
        if (driveRemaining > 0)
        {
            current += (goal - current) / float (driveRemaining);
            --driveRemaining;
        }
        driveGain = voice.slope * std::pow (10.0f, current * .05f);
        regular = direct.process (*this, now, {}, stereo);
        if (useLinear)
            delayed = linear.process (*this, prior, correction, stereo);
    }

private:
    void shape (Block& x) const noexcept
    {
        for (auto& v : x)
        {
            const float u = soft (v * driveGain);
            v = u * (voice.body + voice.even * u);
        }
    }

    Lane direct, linear;
    const SoftClip& soft;
    const int smoothing;
    const float dcCut, topCut;
    const std::array<Voice, 3> voices;
    Voice voice {};
    int selected = 0, remaining = 0, driveRemaining = 0;
    bool active = false, enabled = false;
    float current = 0, goal = 0, driveGain = 1;
};
}
