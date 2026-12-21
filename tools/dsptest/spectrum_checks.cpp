#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "plugin/CurveMap.h"
#include "plugin/Spectrum.h"
#include "plugin/SpectrumTap.h"

template <typename T>
static T worseOf (T a, T b) { return b != b ? b : std::max (a, b); }

namespace
{
int checks = 0;
int failures = 0;

void expectNear (double got, double want, double tol, const std::string& tag)
{
    ++checks;
    const double err = std::abs (got - want);
    if (! (err <= tol) || ! std::isfinite (got))
    {
        ++failures;
        std::printf ("FAIL %-58s got %.17g, want %.17g (err %.3g > %.3g)\n",
                     tag.c_str(), got, want, err, tol);
    }
}

void expectTrue (bool ok, const std::string& tag)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::printf ("FAIL %s\n", tag.c_str());
    }
}

constexpr double kPi = 3.14159265358979323846;

using namespace rookeq;

std::vector<double> scratchRe (spectrum::kMaxSize), scratchIm (spectrum::kMaxSize);
std::vector<double> power (spectrum::kMaxBins), binDb (spectrum::kMaxBins);
std::vector<float>  block (spectrum::kMaxSize);

void fillSine (int size, double sr, double f, double amp, double phase = 0.0)
{
    for (int n = 0; n < size; ++n)
        block[size_t (n)] = float (amp * std::cos (2.0 * kPi * f * double (n) / sr + phase));
}

double peakColumnDb (int size, double sr, int numColumns, std::vector<double>& colDb)
{
    spectrum::powerSpectrum (block.data(), size, scratchRe.data(), scratchIm.data(), power.data());
    const int bins = size / 2 + 1;
    spectrum::binLevelsDb (power.data(), bins, size, binDb.data());
    colDb.assign (size_t (numColumns), spectrum::kSilentDb);
    spectrum::columnLevelsDb (binDb.data(), bins, size, sr, numColumns, 0.0, colDb.data());
    return *std::max_element (colDb.begin(), colDb.end());
}

double peakBinDb (int size, double sr, double* atFreq = nullptr)
{
    spectrum::powerSpectrum (block.data(), size, scratchRe.data(), scratchIm.data(), power.data());
    const int bins = size / 2 + 1;
    spectrum::binLevelsDb (power.data(), bins, size, binDb.data());
    int best = 1;
    for (int k = 1; k < bins; ++k)
        if (binDb[size_t (k)] > binDb[size_t (best)])
            best = k;
    if (atFreq != nullptr)
        *atFreq = double (best) * sr / double (size);
    return binDb[size_t (best)];
}

void naiveDft (const double* re, const double* im, int size,
               std::vector<double>& outRe, std::vector<double>& outIm)
{
    outRe.assign (size_t (size), 0.0);
    outIm.assign (size_t (size), 0.0);
    for (int k = 0; k < size; ++k)
        for (int n = 0; n < size; ++n)
        {
            const double a = -2.0 * kPi * double (k) * double (n) / double (size);
            const double c = std::cos (a), s = std::sin (a);
            outRe[size_t (k)] += re[size_t (n)] * c - im[size_t (n)] * s;
            outIm[size_t (k)] += re[size_t (n)] * s + im[size_t (n)] * c;
        }
}

int kNearOf (double f, double binHz) noexcept { return int (f / binHz + 0.5); }

const double kRates[] = { 44100.0, 48000.0, 96000.0 };
const int    kColumnWidths[] = { 686, 966, 1176, 2386 };
constexpr int kNumRates  = 3;
constexpr int kNumWidths = 4;
static_assert (sizeof (kRates)        / sizeof (kRates[0])        == kNumRates,  "");
static_assert (sizeof (kColumnWidths) / sizeof (kColumnWidths[0]) == kNumWidths, "");
}

int main()
{
    using namespace rookeq::spectrum;

    {
        std::puts ("FFT against direct DFT");

        double worstDft = 0.0;
        for (int size : { 64, 256 })
        {
            std::vector<double> re (size_t (size), 0.0), im (size_t (size), 0.0);
            std::uint32_t s = 12345u;
            for (int n = 0; n < size; ++n)
            {
                s = s * 1664525u + 1013904223u;
                re[size_t (n)] = double (int (s >> 8) % 2001 - 1000) / 1000.0;
                s = s * 1664525u + 1013904223u;
                im[size_t (n)] = double (int (s >> 8) % 2001 - 1000) / 1000.0;
            }

            std::vector<double> wantRe, wantIm;
            naiveDft (re.data(), im.data(), size, wantRe, wantIm);

            std::vector<double> gotRe (re), gotIm (im);
            fft (gotRe.data(), gotIm.data(), size);

            double worst = 0.0;
            for (int k = 0; k < size; ++k)
                worst = worseOf (worst, std::hypot (gotRe[size_t (k)] - wantRe[size_t (k)],
                                                     gotIm[size_t (k)] - wantIm[size_t (k)]));
            worstDft = worseOf (worstDft, worst / double (size));
            expectTrue (worst / double (size) < 1e-13,
                        "FFT matches the naive DFT at size " + std::to_string (size));
        }
        std::printf ("  worst FFT-vs-DFT disagreement, normalised by N: %.3g\n", worstDft);

        double worstParseval = 0.0;
        for (int i = 0; i < kNumSizes; ++i)
        {
            const int size = sizeForIndex (i);
            std::vector<double> re (size_t (size), 0.0), im (size_t (size), 0.0);
            std::uint32_t s = 99991u;
            double energy = 0.0;
            for (int n = 0; n < size; ++n)
            {
                s = s * 1664525u + 1013904223u;
                re[size_t (n)] = double (int (s >> 8) % 2001 - 1000) / 1000.0;
                energy += re[size_t (n)] * re[size_t (n)];
            }
            fft (re.data(), im.data(), size);
            double spectral = 0.0;
            for (int k = 0; k < size; ++k)
                spectral += re[size_t (k)] * re[size_t (k)] + im[size_t (k)] * im[size_t (k)];

            const double rel = std::abs (spectral - double (size) * energy) / (double (size) * energy);
            worstParseval = worseOf (worstParseval, rel);
            expectTrue (rel < 1e-12, "Parseval holds at size " + std::to_string (size));
        }
        std::printf ("  worst Parseval relative error over all four sizes: %.3g\n", worstParseval);

        {
            const int size = 1024;
            std::vector<double> re (size_t (size), 0.0), im (size_t (size), 0.0);
            for (int n = 0; n < size; ++n)
                re[size_t (n)] = hann (n, size);
            fft (re.data(), im.data(), size);

            expectNear (std::hypot (re[0], im[0]), 0.5 * size, 1e-9,
                        "Hann DFT: bin 0 is N/2");
            expectNear (std::hypot (re[1], im[1]), 0.25 * size, 1e-9,
                        "Hann DFT: bin 1 is N/4");
            expectNear (std::hypot (re[size_t (size - 1)], im[size_t (size - 1)]), 0.25 * size, 1e-9,
                        "Hann DFT: bin -1 is N/4");
            double leak = 0.0;
            for (int k = 2; k <= size - 2; ++k)
                leak = std::max (leak, std::hypot (re[size_t (k)], im[size_t (k)]));
            expectTrue (leak < 1e-9 * size, "Hann DFT: every other bin is zero");
            std::printf ("  worst non-zero Hann bin outside {-1,0,+1}: %.3g (of N/2 = %d)\n",
                         leak, size / 2);
        }
    }

    double worstCal = 0.0;
    std::string worstCalWhere;
    {
        std::puts ("Sine level calibration");
        constexpr double kBound = 0.15;

        const double levels[] = { 0.0, -6.0, -12.0, -24.0, -40.0, -60.0 };

        for (int si = 0; si < kNumSizes; ++si)
        {
            const int size = sizeForIndex (si);
            for (double sr : kRates)
            {
                const double binHz = sr / double (size);

                const double binOffsets[] = { 4.0, 4.5, 17.0, 17.25, 64.5, 200.0,
                                              600.5, 1000.0 };

                for (double bo : binOffsets)
                {
                    const double f = bo * binHz;
                    if (f < curve::kMinF || f > 0.45 * sr || f > curve::kMaxF)
                        continue;

                    for (double db : levels)
                    {
                        const double amp = std::pow (10.0, db / 20.0);
                        fillSine (size, sr, f, amp);
                        double at = 0.0;
                        const double got = peakBinDb (size, sr, &at);
                        const double err = std::abs (got - db);
                        if (err > worstCal)
                        {
                            worstCal = err;
                            char buf[160];
                            std::snprintf (buf, sizeof (buf),
                                           "N=%d sr=%.0f f=%.2f Hz (bin %.2f) at %.1f dBFS -> %.4f",
                                           size, sr, f, bo, db, got);
                            worstCalWhere = buf;
                        }
                        expectNear (got, db, kBound,
                                    "N=" + std::to_string (size) + " sr=" + std::to_string (int (sr))
                                        + " bin " + std::to_string (bo) + " at "
                                        + std::to_string (int (db)) + " dBFS");
                    }
                }
            }
        }
        std::printf ("  worst calibration error over the whole grid: %.4f dB\n", worstCal);
        std::printf ("  at %s\n", worstCalWhere.c_str());

        {
            const int size = 4096;
            const double sr = 48000.0, binHz = sr / double (size);
            fillSine (size, sr, 100.0 * binHz, 1.0);
            const double onCentre = peakBinDb (size, sr);
            fillSine (size, sr, 100.5 * binHz, 1.0);
            const double halfBin = peakBinDb (size, sr);
            const double loss = onCentre - halfBin;
            expectNear (loss, 0.0885, 0.010, "half-bin scalloping loss is the predicted 0.0885 dB");
            std::printf ("  scalloping: on-centre %.4f dB, half-bin %.4f dB, loss %.4f dB\n",
                         onCentre, halfBin, loss);
        }

        {
            const int size = 4096;
            const double sr = 48000.0;
            double lo = 1e9, hi = -1e9;
            for (int p = 0; p < 8; ++p)
            {
                fillSine (size, sr, 997.0, std::pow (10.0, -12.0 / 20.0), double (p) * kPi / 4.0);
                const double got = peakBinDb (size, sr);
                lo = std::min (lo, got);
                hi = std::max (hi, got);
            }
            expectTrue (hi - lo < 0.02, "a tone's reading does not depend on its phase");
            std::printf ("  phase spread over 8 phases at 997 Hz: %.4f dB\n", hi - lo);
        }

        {
            const int size = 4096;
            const double sr = 48000.0;
            for (int n = 0; n < size; ++n)
                block[size_t (n)] = float (std::pow (10.0, -6.0 / 20.0)
                                               * std::cos (2.0 * kPi * 220.0 * double (n) / sr)
                                         + std::pow (10.0, -40.0 / 20.0)
                                               * std::cos (2.0 * kPi * 1245.0 * double (n) / sr));
            powerSpectrum (block.data(), size, scratchRe.data(), scratchIm.data(), power.data());
            binLevelsDb (power.data(), size / 2 + 1, size, binDb.data());
            const int kLoud  = int (220.0 / (sr / double (size)) + 0.5);
            const int kQuiet = int (1245.0 / (sr / double (size)) + 0.5);
            expectNear (binDb[size_t (kLoud)],  -6.0, 0.15, "two tones: the -6 dBFS one reads -6");
            expectNear (binDb[size_t (kQuiet)], -40.0, 0.15, "two tones: the -40 dBFS one reads -40");
            std::printf ("  two tones together: %.4f dB and %.4f dB\n",
                         binDb[size_t (kLoud)], binDb[size_t (kQuiet)]);
        }
    }

    {
        std::puts ("Normalizer error controls");
        const int size = 4096;
        const double sr = 48000.0, binHz = sr / double (size);

        double worstSingle = 0.0;
        for (double bo : { 100.0, 100.25, 100.5, 100.75 })
        {
            fillSine (size, sr, bo * binHz, 1.0);
            powerSpectrum (block.data(), size, scratchRe.data(), scratchIm.data(), power.data());
            double peak = 0.0;
            for (int k = 1; k < size / 2; ++k)
                peak = worseOf (peak, power[size_t (k)]);
            const double db = 20.0 * std::log10 (4.0 * std::sqrt (peak) / double (size));
            worstSingle = worseOf (worstSingle, std::abs (db));
        }
        expectTrue (worstSingle > 0.15,
                    "the single-peak-bin normaliser FAILS the calibration bound");
        std::printf ("  single peak bin: worst error %.4f dB (bound %.2f) - would pass on a\n"
                     "    bin centre and fail between them, which is why it is not enough\n",
                     worstSingle, 0.15);

        {
            fillSine (size, sr, 100.0 * binHz, 1.0);
            powerSpectrum (block.data(), size, scratchRe.data(), scratchIm.data(), power.data());
            const int k0 = 100;
            const double sum = power[size_t (k0 - 1)] + power[size_t (k0)] + power[size_t (k0 + 1)];
            const double coherent = 20.0 * std::log10 (4.0 * std::sqrt (sum) / double (size));
            const double shipped  = 20.0 * std::log10 (std::sqrt (sum * kLobeNorm) / double (size));
            expectTrue (std::abs (coherent) > 0.15,
                        "the coherent-gain normaliser FAILS the calibration bound");
            expectNear (shipped, 0.0, 1e-6, "the shipped normaliser is exact on a bin centre");
            std::printf ("  coherent gain over three bins: %.4f dB - a uniform %+.4f dB offset\n"
                         "    on every reading, invisible by eye at every setting\n",
                         coherent, coherent);
        }

        {
            fillSine (size, sr, 100.5 * binHz, 1.0);
            for (int n = 0; n < size; ++n)
            {
                scratchRe[size_t (n)] = double (block[size_t (n)]);
                scratchIm[size_t (n)] = 0.0;
            }
            fft (scratchRe.data(), scratchIm.data(), size);
            double peak = 0.0;
            for (int k = 1; k < size / 2; ++k)
                peak = worseOf (peak, std::hypot (scratchRe[size_t (k)], scratchIm[size_t (k)]));
            const double db = 20.0 * std::log10 (4.0 * peak / double (size));
            expectTrue (std::abs (db) > 1.0, "an unwindowed off-bin tone reads visibly wrong");
            std::printf ("  no window, off-bin tone: %.4f dB\n", db);
        }
    }

    {
        std::puts ("FFT bin to column mapping");
        std::vector<double> colDb;

        for (int si = 0; si < kNumSizes; ++si)
        for (int width : kColumnWidths)
        {
            for (double sr : kRates)
            {
                const int size = sizeForIndex (si);

                const double binHz = sr / double (size);

                double worstOffset = 0.0, worstOwnCol = 0.0, worstPeakCol = 0.0;
                for (double f : { 40.0, 100.0, 440.0, 1000.0, 4000.0, 12000.0 })
                {
                    if (f > 0.45 * sr || f < 4.0 * binHz)
                        continue;
                    const double level = -12.0;
                    fillSine (size, sr, f, std::pow (10.0, level / 20.0));
                    const double peak = peakColumnDb (size, sr, width, colDb);

                    const int    kNear = kNearOf (f, binHz);
                    const int    binCol = std::min (width - 1,
                                                    int (curve::fToX (double (kNear) * binHz,
                                                                      0.0, double (width), 0.0)));
                    const int    wantCol = std::min (width - 1,
                                                     int (curve::fToX (f, 0.0, double (width), 0.0)));

                    expectNear (peak, level, 0.15,
                                "a " + std::to_string (int (f)) + " Hz tone's trace peaks at "
                                    "its own level at width " + std::to_string (width)
                                    + " N " + std::to_string (size)
                                    + " sr " + std::to_string (int (sr)));

                    expectNear (colDb[size_t (binCol)], peak, 1e-9,
                                "a " + std::to_string (int (f)) + " Hz tone peaks at its own "
                                    "bin's column at width " + std::to_string (width)
                                    + " N " + std::to_string (size)
                                    + " sr " + std::to_string (int (sr)));

                    worstOffset  = worseOf (worstOffset, peak - colDb[size_t (wantCol)]);
                    worstOwnCol  = std::max (worstOwnCol,
                                             std::abs (colDb[size_t (wantCol)] - level));
                    worstPeakCol = worseOf (worstPeakCol, std::abs (double (binCol - wantCol)));
                }
                if (width == 966 && sr == 48000.0 && size == 4096)
                    std::printf ("  bin quantisation at 966 px / 48 kHz / N=4096: a tone's OWN "
                                 "column reads up to %.4f dB low,\n    and its bin's column sits "
                                 "up to %.0f column(s) from it\n", worstOwnCol, worstPeakCol);
                if (width == 966 && sr == 48000.0 && size == 4096)
                    std::printf ("  worst shortfall in a tone's OWN column (966 px, 48 kHz, "
                                 "N=4096): %.4f dB\n", worstOffset);

                fillSine (size, sr, 1000.0, 0.5);
                peakColumnDb (size, sr, width, colDb);
                bool allFinite = true;
                for (double d : colDb)
                    allFinite = allFinite && std::isfinite (d);
                expectTrue (allFinite,
                            "every column has a finite reading at width " + std::to_string (width)
                                + " sr " + std::to_string (int (sr))
                                + " N " + std::to_string (size));

                const double nyq = 0.5 * sr;
                if (nyq < curve::kMaxF)
                {
                    const int firstAbove = int (std::ceil (curve::fToX (nyq, 0.0, double (width), 0.0)));
                    bool silentAbove = true;
                    for (int i = firstAbove + 1; i < width; ++i)
                        silentAbove = silentAbove && (colDb[size_t (i)] <= kSilentDb);
                    expectTrue (silentAbove,
                                "columns above Nyquist read silent at sr "
                                    + std::to_string (int (sr)) + " width "
                                    + std::to_string (width)
                                    + " N " + std::to_string (size));
                }
            }
        }

        for (int i = 0; i < kNumSizes; ++i)
        {
            const int size = sizeForIndex (i);
            const double binHz = 48000.0 / double (size);
            const double crossover = binHz * 966.0 / curve::logSpan();
            std::printf ("  N=%5d at 48 kHz: bin %6.2f Hz, columns cross one bin at %8.1f Hz\n",
                         size, binHz, crossover);
        }

        std::printf ("  a tone's plateau width in columns, 966 px panel at 48 kHz:\n");
        for (int i = 0; i < kNumSizes; ++i)
        {
            const int size = sizeForIndex (i);
            std::printf ("    N=%5d: ", size);
            for (double f : { 40.0, 100.0, 440.0, 1000.0, 4000.0, 12000.0 })
            {
                fillSine (size, 48000.0, f, 0.5);
                const double peak = peakColumnDb (size, 48000.0, 966, colDb);
                int wide = 0;
                for (double d : colDb)
                    if (d >= peak - 1e-9)
                        ++wide;
                std::printf ("%6.0f Hz: %3d  ", f, wide);
            }
            std::printf ("\n");
        }

        {
            double worstAtCentre = 0.0;
            for (int si = 0; si < kNumSizes; ++si)
            for (int width : kColumnWidths)
            for (double sr : kRates)
            {
                const int size = sizeForIndex (si), bins = size / 2 + 1;
                const double binHz = sr / double (size);
                for (double f : { 40.0, 100.0, 440.0, 1000.0, 4000.0,
                                  1.5 * binHz, 4.5 * binHz, 64.5 * binHz, 600.5 * binHz })
                {
                    const int kAt = kNearOf (f, binHz);
                    if (f > 0.45 * sr || kAt < 1 || double (kAt) * binHz < curve::kMinF
                        || double (kAt) * binHz > curve::kMaxF)
                        continue;
                    fillSine (size, sr, f, std::pow (10.0, -12.0 / 20.0));
                    peakColumnDb (size, sr, width, colDb);
                    const int kPeak = kAt;
                    const int col = std::min (width - 1,
                                              int (curve::fToX (double (kPeak) * binHz,
                                                                0.0, double (width), 0.0)));
                    const std::string at = " at N=" + std::to_string (size)
                                         + " sr=" + std::to_string (int (sr))
                                         + " width=" + std::to_string (width);

                    expectTrue (colDb[size_t (col)] >= binDb[size_t (kPeak)] - 1e-12,
                                "the column holding bin " + std::to_string (kPeak)
                                    + "'s centre never under-reports it" + at);

                    const double cLo = curve::kMinF * std::exp ((double (col)       / double (width)) * curve::logSpan());
                    const double cHi = curve::kMinF * std::exp ((double (col + 1.0) / double (width)) * curve::logSpan());
                    const int nLo = int (std::ceil (cLo / binHz));
                    const int nHi = std::min (int (std::ceil (cHi / binHz)) - 1, bins - 1);
                    if (nHi == nLo)
                    {
                        worstAtCentre = std::max (worstAtCentre,
                                                  std::abs (colDb[size_t (col)] - binDb[size_t (kPeak)]));
                        expectNear (colDb[size_t (col)], binDb[size_t (kPeak)], 1e-12,
                                    "the column holding bin " + std::to_string (kPeak)
                                        + "'s centre alone reports it exactly" + at);
                    }
                }
            }
            std::printf ("  worst disagreement at a bin centre's own column, over all "
                         "%d block sizes x %d rates x %d widths: %.3g dB\n",
                         kNumSizes, kNumRates, kNumWidths, worstAtCentre);
        }

        {
            int worstShippedRun = 1, worstNearestRun = 1;
            double worstLineErr = 0.0;
            long long narrowChecked = 0, wideChecked = 0, silentLow = 0, silentHigh = 0;

            for (int si = 0; si < kNumSizes; ++si)
            for (int width : kColumnWidths)
            for (double sr : kRates)
            {
                const int size = sizeForIndex (si), bins = size / 2 + 1;
                const double binHz = sr / double (size);
                const double w = double (width);
                const double topHz = double (bins - 1) * binHz;

                auto edgeLo = [&] (int i)
                    { return curve::kMinF * std::exp ((double (i) / w) * curve::logSpan()); };
                auto edgeHi = [&] (int i)
                    { return curve::kMinF * std::exp ((double (i + 1.0) / w) * curve::logSpan()); };

                std::vector<double> ramp (size_t (bins), 0.0);
                for (int k = 0; k < bins; ++k)
                    ramp[size_t (k)] = -80.0 + 0.05 * double (k);

                std::vector<double> out (size_t (width), 0.0);
                columnLevelsDb (ramp.data(), bins, size, sr, width, 0.0, out.data());

                int lo = width, hi = -1;
                for (int i = 0; i < width; ++i)
                    if (edgeLo (i) >= binHz && edgeHi (i) <= topHz)
                    { lo = std::min (lo, i); hi = std::max (hi, i); }

                auto worstRun = [&] (const std::vector<double>& v)
                {
                    int worst = 1, run = 1;
                    for (int i = lo + 1; i <= hi; ++i)
                    {
                        run = (v[size_t (i)] == v[size_t (i - 1)]) ? run + 1 : 1;
                        worst = worseOf (worst, run);
                    }
                    return worst;
                };

                const std::string where = " at N=" + std::to_string (size)
                                        + " sr=" + std::to_string (int (sr))
                                        + " width=" + std::to_string (width);

                if (hi > lo)
                {
                    const int shippedRun = worstRun (out);
                    worstShippedRun = worseOf (worstShippedRun, shippedRun);
                    expectTrue (shippedRun == 1,
                                "no two adjacent columns are equal on a strictly rising "
                                "spectrum" + where);

                    std::vector<double> nearest (size_t (width), 0.0);
                    for (int i = 0; i < width; ++i)
                    {
                        const double fLo = edgeLo (i), fHi = edgeHi (i);
                        int kLo = int (std::ceil (fLo / binHz));
                        int kHi = int (std::ceil (fHi / binHz)) - 1;
                        if (kHi < kLo)
                            kLo = kHi = int (std::floor (0.5 * (fLo + fHi) / binHz + 0.5));
                        kLo = std::max (kLo, 1);
                        kHi = std::min (kHi, bins - 1);
                        double best = kSilentDb;
                        for (int k = kLo; k <= kHi; ++k)
                            best = std::max (best, ramp[size_t (k)]);
                        nearest[size_t (i)] = best;
                    }
                    const int nearestRun = worstRun (nearest);
                    worstNearestRun = worseOf (worstNearestRun, nearestRun);
                    expectTrue (nearestRun > 1,
                                "nearest-bin control shows stair steps" + where);
                }

                for (int i = 0; i < width; ++i)
                {
                    if (edgeHi (i) < binHz)
                    {
                        ++silentLow;
                        expectTrue (out[size_t (i)] <= kSilentDb,
                                    "a column wholly below bin 1's centre is silent" + where);
                    }
                    else if (edgeLo (i) > topHz)
                    {
                        ++silentHigh;
                        expectTrue (out[size_t (i)] <= kSilentDb,
                                    "a column wholly above the last bin's centre is "
                                    "silent" + where);
                    }
                }

                {
                    double loBin = ramp[1], hiBin = ramp[1];
                    for (int k = 1; k <= bins - 1; ++k)
                    { loBin = std::min (loBin, ramp[size_t (k)]);
                      hiBin = std::max (hiBin, ramp[size_t (k)]); }
                    bool inRange = true;
                    for (int i = 0; i < width; ++i)
                        inRange = inRange && (out[size_t (i)] <= kSilentDb
                                              || (out[size_t (i)] >= loBin - 1e-12
                                                  && out[size_t (i)] <= hiBin + 1e-12));
                    expectTrue (inRange,
                                "no column reads a level outside the bins' own range" + where);
                }

                {
                    const double fTop = topHz, fBot = binHz;
                    if (fTop >= curve::kMinF && fTop <= curve::kMaxF)
                    {
                        const int c = std::min (width - 1,
                                                int (curve::fToX (fTop, 0.0, w, 0.0)));
                        expectNear (out[size_t (c)], ramp[size_t (bins - 1)], 1e-12,
                                    "the column holding the last bin's centre reports "
                                    "it exactly" + where);
                    }
                    if (fBot >= curve::kMinF && fBot <= curve::kMaxF)
                    {
                        const int c = std::min (width - 1,
                                                int (curve::fToX (fBot, 0.0, w, 0.0)));
                        expectNear (out[size_t (c)], ramp[1], 1e-12,
                                    "the column holding bin 1's centre reports it "
                                    "exactly" + where);
                    }
                }

            for (int dir = 0; dir < 2; ++dir)
            {
                const double a = dir == 0 ? -80.0 : -20.0;
                const double b = dir == 0 ?  0.05 : -0.05;
                std::vector<double> line (size_t (bins), 0.0), got (size_t (width), 0.0);
                for (int k = 0; k < bins; ++k)
                    line[size_t (k)] = a + b * double (k);
                columnLevelsDb (line.data(), bins, size, sr, width, 0.0, got.data());

                double worstLine = 0.0;
                for (int i = 0; i < width; ++i)
                {
                    const double fLo = edgeLo (i), fHi = edgeHi (i);

                    if (fLo < binHz || fHi > topHz)
                        continue;

                    const int kLo = int (std::ceil (fLo / binHz));
                    const int kHi = int (std::ceil (fHi / binHz)) - 1;

                    double want;
                    if (kHi < kLo)
                    {
                        want = std::max (a + b * (fLo / binHz), a + b * (fHi / binHz));
                        ++narrowChecked;
                    }
                    else
                    {
                        want = std::max (a + b * double (kLo), a + b * double (kHi));
                        ++wideChecked;
                    }
                    worstLine = worseOf (worstLine, std::abs (got[size_t (i)] - want));
                }
                worstLineErr = worseOf (worstLineErr, worstLine);
                expectTrue (worstLine < 1e-12,
                            std::string ("on a ") + (b > 0.0 ? "rising" : "falling")
                                + " linear spectrum every column is the interpolant's "
                                  "maximum" + where);
            }
            }

            std::printf ("  linear spectrum, both directions, over %d block sizes x %d rates "
                         "x %d widths:\n    worst column error %.3g dB over %lld narrow + "
                         "%lld wide columns\n",
                         kNumSizes, kNumRates, kNumWidths, worstLineErr,
                         narrowChecked, wideChecked);
            expectTrue (narrowChecked == 72558 && wideChecked == 45890,
                        "every column the linear-spectrum block names was compared");
            std::printf ("  longest run of identical columns, bin 1's centre to the last "
                         "bin's centre: shipped %d, nearest-bin %d\n",
                         worstShippedRun, worstNearestRun);
            std::printf ("  columns asserted silent: %lld below bin 1's centre, %lld above "
                         "the last bin's\n", silentLow, silentHigh);
        }
    }

    {
    {
        // At 32 kHz the display extends past Nyquist.
        std::puts ("Display above Nyquist");

        const double sr = 32000.0;
        long long aboveNyquist = 0;
        std::vector<double> colDb;

        for (int i = 0; i < kNumSizes; ++i)
        {
            const int size = sizeForIndex (i);
            for (int width : kColumnWidths)
            {
                fillSine (size, sr, 1000.0, 0.5);
                peakColumnDb (size, sr, width, colDb);

                const int firstAbove =
                    int (std::ceil (curve::fToX (0.5 * sr, 0.0, double (width), 0.0)));
                bool silent = true;
                for (int c = firstAbove + 1; c < width; ++c)
                {
                    silent = silent && (colDb[size_t (c)] <= kSilentDb);
                    ++aboveNyquist;
                }
                expectTrue (silent,
                            "at 32 kHz every column above Nyquist reads silent, N="
                                + std::to_string (size) + " width=" + std::to_string (width));
            }
        }

        expectTrue (aboveNyquist == 652,
                    "the above-Nyquist silence rule is exercised, and by how many columns");
        std::printf ("  %lld column(s) above Nyquist asserted silent at 32 kHz\n",
                     aboveNyquist);
    }

        std::puts ("Low-frequency limit by block size");
        for (int i = 0; i < kNumSizes; ++i)
        {
            const int size = sizeForIndex (i);
            const double sr = 48000.0, binHz = sr / double (size);
            std::printf ("  N=%5d (bin %6.2f Hz): ", size, binHz);
            for (double bo : { 1.0, 1.5, 2.0, 3.0, 4.0 })
            {
                fillSine (size, sr, bo * binHz, 1.0);
                std::printf ("bin %.1f -> %+7.3f dB  ", bo, peakBinDb (size, sr));
            }
            std::printf ("\n");
        }
        for (int i = 0; i < kNumSizes; ++i)
        {
            const int size = sizeForIndex (i);
            const double sr = 48000.0, binHz = sr / double (size);
            fillSine (size, sr, 1.0 * binHz, 1.0);
            const double wantBin1 = 20.0 * std::log10 (std::sqrt ((0.25 * 0.25 + 0.125 * 0.125)
                                                                  * kLobeNorm));
            expectNear (peakBinDb (size, sr), wantBin1, 1.0e-3,
                        "N=" + std::to_string (size)
                            + ": a tone at the first bin reads its own two surviving taps");
        }
    }

    {
        std::puts ("Smoothing loss by setting");
        const int size = 4096, width = 966;
        const double sr = 48000.0;
        std::vector<double> colDb, outDb (size_t (width), 0.0);

        fillSine (size, sr, 1000.0, std::pow (10.0, -12.0 / 20.0));
        const double unsmoothed = peakColumnDb (size, sr, width, colDb);
        expectNear (unsmoothed, -12.0, 0.15, "unsmoothed, a -12 dBFS tone reads -12");

        for (double frac : { 0.0, 1.0 / 12.0, 1.0 / 6.0, 1.0 / 3.0 })
        {
            const int half = smoothingHalfColumns (frac, width);
            smoothDb (colDb.data(), width, half, outDb.data());
            const double peak = *std::max_element (outDb.begin(), outDb.end());
            std::printf ("  1/%-4.0f octave (half-width %2d columns): peak %+8.4f dB, loss %6.4f dB\n",
                         frac > 0.0 ? 1.0 / frac : 0.0, half, peak, unsmoothed - peak);
            if (frac == 0.0)
                expectNear (peak, unsmoothed, 0.0, "smoothing Off changes nothing at all");
            else
            {
                expectTrue (peak <= unsmoothed + 1e-9,
                            "smoothing never RAISES a peak");
                const double colsPerOct = double (width) * std::log (2.0) / curve::logSpan();
                expectNear (2.0 * double (half) / colsPerOct, frac,
                            1.0 / colsPerOct + 1e-12,
                            "the window really spans the octave fraction asked for, 1/"
                                + std::to_string (int (1.0 / frac + 0.5)));
            }
        }

        smoothDb (colDb.data(), width, smoothingHalfColumns (0.0, width), outDb.data());
        bool identical = true;
        for (int i = 0; i < width; ++i)
            identical = identical && (outDb[size_t (i)] == colDb[size_t (i)]);
        expectTrue (identical, "smoothing Off is bit-identical to the input");
    }

    {
        std::puts ("Trace ballistics and peak hold");

        expectNear (traceStep (-80.0, -10.0, 0.5), -10.0, 0.0, "the trace rises instantly");
        expectNear (traceStep (-400.0, 0.0, 0.5), 0.0, 0.0,
                    "the trace rises instantly from the silent floor");
        expectNear (traceStep (-10.1, -10.0, 0.5), -10.0, 0.0,
                    "the trace rises instantly over a tenth of a dB too");

        expectNear (traceStep (-10.0, -80.0, 0.5), -10.5, 1e-12, "the trace falls by one step");
        expectNear (traceStep (-10.0, -10.2, 0.5), -10.2, 1e-12,
                    "a fall never overshoots its target");

        expectNear (speedDbPerSecond (0), 10.0, 0.0, "speed Slow is 10 dB/s");
        expectNear (speedDbPerSecond (1), 30.0, 0.0, "speed Medium is 30 dB/s");
        expectNear (speedDbPerSecond (2), 90.0, 0.0, "speed Fast is 90 dB/s");
        expectTrue (speedDbPerSecond (0) < speedDbPerSecond (1)
                        && speedDbPerSecond (1) < speedDbPerSecond (2),
                    "the speeds are ordered slow < medium < fast");
        expectNear (speedDbPerSecond (-1), 30.0, 0.0, "an out-of-range speed reads Medium");
        expectNear (speedDbPerSecond (99), 30.0, 0.0, "an out-of-range speed reads Medium");

        expectTrue (std::isfinite (traceStep (std::nan (""), -20.0, 0.5)),
                    "a NaN current is sanitised");
        expectTrue (std::isfinite (traceStep (-20.0, std::nan (""), 0.5)),
                    "a NaN target is sanitised");

        {
            expectNear (traceFallDbPerSecond (-10.0, kSpeedFastDbPerSecond),
                        kSpeedFastDbPerSecond, 0.0,
                        "a real, above-floor target still tracks at the chosen speed");
            expectNear (traceFallDbPerSecond (kAnalyzerFloorDb - 0.001, kSpeedFastDbPerSecond),
                        kTraceStopFallDbPerSecond, 0.0,
                        "just below the floor falls at the fixed settle rate, not Fast's");
            expectNear (traceFallDbPerSecond (kAnalyzerFloorDb, kSpeedSlowDbPerSecond),
                        kTraceStopFallDbPerSecond, 0.0,
                        "AT the floor is already the settle rate - the boundary is inclusive");
            expectNear (traceFallDbPerSecond (kAnalyzerFloorDb + 0.001, kSpeedFastDbPerSecond),
                        kSpeedFastDbPerSecond, 0.0,
                        "a hair above the floor is still real content, still Fast's own rate");

            expectTrue (std::isfinite (traceFallDbPerSecond (std::nan (""), kSpeedFastDbPerSecond)),
                        "a NaN target does not poison the fall rate");

            expectNear (kTraceStopFallDbPerSecond, 30.0, 0.0,
                        "the settle rate is pinned, not derived from a speed setting "
                        "that could move out from under it");
            expectTrue (kTraceStopFallDbPerSecond < kSpeedFastDbPerSecond,
                        "the settle rate is gentler than Fast - the whole point of this");
        }

        {
            int dwell = 0;
            double hold = holdStep (kSilentDb, -20.0, dwell, 3, 0.1);
            expectNear (hold, -20.0, 0.0, "hold takes a new peak at once");
            expectTrue (dwell == 3, "hold arms its dwell on a new peak");
            for (int i = 0; i < 3; ++i)
                hold = holdStep (hold, -60.0, dwell, 3, 0.1);
            expectNear (hold, -20.0, 0.0, "hold sits still for the whole dwell");
            hold = holdStep (hold, -60.0, dwell, 3, 0.1);
            expectNear (hold, -20.1, 1e-12, "hold falls once the dwell is spent");
            expectTrue (kHoldFallDbPerSecond < speedDbPerSecond (0),
                        "the hold falls slower than the slowest trace");
        }

        expectTrue (kNumHoldTimes == 4, "there are four hold settings");
        expectNear (holdTimeForIndex (0), 1.0, 0.0, "hold setting 0 is 1 s");
        expectNear (holdTimeForIndex (1), 3.0, 0.0, "hold setting 1 is 3 s");
        expectNear (holdTimeForIndex (2), 5.0, 0.0, "hold setting 2 is 5 s");
        expectTrue (holdIsInfinite (3), "hold setting 3 is infinite");
        for (int i = 0; i < 3; ++i)
            expectTrue (! holdIsInfinite (i) && holdTimeForIndex (i) > 0.0,
                        "every finite hold setting is a positive duration");

        expectNear (holdTimeForIndex (-1), 3.0, 0.0, "an out-of-range hold reads 3 s");
        expectNear (holdTimeForIndex (99), 3.0, 0.0, "an out-of-range hold reads 3 s");
        expectTrue (! holdIsInfinite (-1) && ! holdIsInfinite (99),
                    "an out-of-range hold is not infinite");

        {
            const double fall = 0.1;
            int dwell = 0;
            double hold = holdStep (kSilentDb, -20.0, dwell, -1, fall);
            expectNear (hold, -20.0, 0.0, "an infinite hold takes a new peak at once");
            expectTrue (dwell == -1, "an infinite hold arms the sentinel, not a count");
            for (int i = 0; i < 60 * 60; ++i)
                hold = holdStep (hold, -90.0, dwell, -1, fall);
            expectNear (hold, -20.0, 0.0,
                        "an infinite hold has not moved after 60 s of a live fall rate");

            hold = holdStep (hold, -10.0, dwell, -1, fall);
            expectNear (hold, -10.0, 0.0, "an infinite hold still takes a higher peak");

            hold = holdStep (hold, -90.0, dwell, 3, fall);
            expectNear (hold, -10.1, 1e-12,
                        "leaving the infinite setting falls at once, stale counter and all");
        }

        {
            expectTrue (firstResolvedColumn (48000.0, 1024, 893, 0.0) == 110,
                        "the 1024 dead region is 110 of 893 columns at 48 kHz");
            expectTrue (firstResolvedColumn (48000.0, 2048, 893, 0.0) == 20,
                        "the 2048 dead region is 20 of 893 columns at 48 kHz");
            expectTrue (firstResolvedColumn (48000.0, 1024, 893, rookeq::curve::kAxisWarp) == 93,
                        "the 1024 dead region is 93 columns at the shipped warp");
            expectTrue (firstResolvedColumn (48000.0, 2048, 893, rookeq::curve::kAxisWarp) == 17,
                        "the 2048 dead region is 17 columns at the shipped warp");

            expectTrue (firstResolvedColumn (48000.0, 4096, 893, 0.0) == 0,
                        "4096 has no dead region at 48 kHz - bin 1 is below the axis floor");
            expectTrue (firstResolvedColumn (48000.0, 8192, 893, 0.0) == 0,
                        "8192 has no dead region at 48 kHz - bin 1 is below the axis floor");

            expectTrue (firstResolvedColumn (48000.0, 1024, 893, 0.0)
                            == firstResolvedColumn (48000.0, 1024, 893, 0.0),
                        "the boundary cannot move between two calls with the same axis");

            expectTrue (firstResolvedColumn (48000.0, 1024, 0, 0.0) == 0,
                        "zero columns returns 0 rather than reading memory");

            expectTrue (firstResolvedColumn (1.0e9, 2, 10, 0.0) == 10,
                        "a bin wider than the entire axis resolves no column");

            {
                const int    testCols = 10;
                const double exactEdge = curve::xToF (4.0, 0.0, double (testCols), 0.0);
                expectTrue (firstResolvedColumn (exactEdge, 1, testCols, 0.0) == 3,
                            "a column landing exactly on bin 1 counts as resolved");
            }
        }

        const int N = 200, fl = 40;

        {
            std::vector<double> m (size_t (N), kSilentDb), t (size_t (N), kSilentDb);
            m[size_t (fl)] = -20.0;
            for (int i = fl + 1; i < N; ++i)
                m[size_t (i)] = -20.5 - 0.08 * double (i - fl - 1);

            inferLowTailDb (m.data(), N, fl, t.data());
            const double anchor = m[size_t (fl)];

            expectTrue (std::abs (t[size_t (fl - 1)] - anchor) < 1.0,
                        "the tail joins at the measured edge, not one column past it");

            expectNear (double (kTailSlopeSpan), 4.0, 0.0,
                        "the tail slope is measured over four columns");

            bool departing = true, onPanel = true, finite = true;
            for (int i = 0; i < fl; ++i)
            {
                const double v = t[size_t (i)];
                if (! std::isfinite (v)) finite = false;
                if (! (v >= kAnalyzerFloorDb && v <= kAnalyzerTopDb)) onPanel = false;
                if (i > 0 && std::abs (v - anchor) > std::abs (t[size_t (i - 1)] - anchor) + 1e-9)
                    departing = false;
            }
            expectTrue (finite,  "every tail column is finite");
            expectTrue (onPanel, "every tail column is inside the panel's dB range");
            expectTrue (departing,
                        "the tail moves steadily away from the join, never doubling back");

            const double slope = (m[size_t (fl + kTailSlopeSpan - 1)] - anchor)
                                      / double (kTailSlopeSpan - 1);
            const double straight = std::abs (slope) * double (fl);
            expectTrue (std::abs (t[0] - anchor) < 0.7 * straight,
                        "the tail flattens rather than running the slope straight out");

            expectTrue (std::abs (t[0] - t[1]) < std::abs (t[size_t (fl - 2)] - t[size_t (fl - 1)]),
                        "each tail step is smaller than the one nearer the join");
        }

        {
            std::vector<double> m (size_t (N), kSilentDb), t (size_t (N), kSilentDb);
            for (int i = fl; i < N; ++i)
                m[size_t (i)] = -40.0 - 1.5 * double (i - fl);
            inferLowTailDb (m.data(), N, fl, t.data());
            expectNear (kTailMaxExcursionDb, 12.0, 0.0,
                        "the tail excursion cap is 12 dB, as the check below assumes");
            expectTrue (std::abs (t[0] - m[size_t (fl)]) <= 12.0 + 1e-9,
                        "a steep slope is held to the excursion cap");
        }

        {
            std::vector<double> m (size_t (N), kSilentDb), t (size_t (N), kSilentDb);
            for (int i = fl; i < N; ++i)
                m[size_t (i)] = -5.0 - 0.5 * double (i - fl);
            inferLowTailDb (m.data(), N, fl, t.data());
            bool onPanel = true;
            for (int i = 0; i < fl; ++i)
                if (! (t[size_t (i)] <= kAnalyzerTopDb && t[size_t (i)] >= kAnalyzerFloorDb))
                    onPanel = false;
            expectTrue (onPanel, "a tail that would leave the panel is clamped to it");
        }

        {
            std::vector<double> m (size_t (N), kSilentDb), t (size_t (N), kSilentDb);
            for (int i = fl; i < N; ++i)
                m[size_t (i)] = -60.0 + 0.08 * double (i - fl);
            inferLowTailDb (m.data(), N, fl, t.data());
            expectTrue (t[0] < m[size_t (fl)],
                        "a spectrum rising to the right tails downward to the left");
        }

        {
            std::vector<double> m (size_t (N), -30.0), t (size_t (N), 123.0);
            inferLowTailDb (m.data(), N, 0, t.data());
            expectNear (t[0], 123.0, 0.0, "a tail with firstLive 0 writes nothing");
            inferLowTailDb (m.data(), N, N, t.data());
            expectNear (t[0], 123.0, 0.0, "a tail with nothing measured writes nothing");

            std::vector<double> t2 (size_t (N), kSilentDb);
            inferLowTailDb (m.data(), N, fl, t2.data());
            expectNear (t2[0], -30.0, 1e-9, "a flat spectrum gives a flat tail");
        }

        {
            const int fl2 = 40;
            std::vector<double> m (size_t (N), kSilentDb), t (size_t (N), kSilentDb);
            for (int i = fl2; i < N; ++i)
                m[size_t (i)] = -30.0 + 10.0 * (1.0 - std::exp (-double (i - fl2) / 1.5));

            inferLowTailDb (m.data(), N, fl2, t.data());
            const double localSlope = m[size_t (fl2 + 1)] - m[size_t (fl2)];
            const double tailSlope   = t[size_t (fl2 - 1)] - t[size_t (fl2 - 2)];

            expectTrue (std::abs (tailSlope - localSlope) < 3.0,
                        "the shipped span keeps the tail's slope close to the real "
                        "slope at the join");

            auto tailAtSpan = [&] (int span) -> double
            {
                const double anchor2 = m[size_t (fl2)];
                const int    usedSpan = std::min (span, N - fl2);
                const double slope2 = usedSpan >= 2
                    ? (m[size_t (fl2 + usedSpan - 1)] - anchor2) / double (usedSpan - 1)
                    : 0.0;
                const double L2 = std::max (4.0, double (fl2) * 0.5);
                auto valueAt = [&] (int i)
                {
                    const double d = double (fl2 - i);
                    double rise = -slope2 * L2 * (1.0 - std::exp (-d / L2));
                    rise = std::min (kTailMaxExcursionDb, std::max (-kTailMaxExcursionDb, rise));
                    return std::min (kAnalyzerTopDb, std::max (kAnalyzerFloorDb, anchor2 + rise));
                };
                return valueAt (fl2 - 1) - valueAt (fl2 - 2);
            };

            const double oldTailSlope = tailAtSpan (16);
            expectTrue (std::abs (oldTailSlope - localSlope) >= 3.0,
                        "and the OLD 16-column span's ACTUAL tail (same formula, "
                        "same damping) would have missed that bound - this scenario "
                        "is chosen to tell the two spans apart, not to flatter either");
        }

        {
            int dwell = 0;
            double hold = holdStep (kSilentDb, -20.0, dwell, 0, 0.1);
            hold = holdStep (hold, -60.0, dwell, 0, 0.1);
            expectNear (hold, -20.1, 1e-12, "a zero dwell falls on the very next frame");
        }
    }

    {
        std::puts ("Vertical scale");
        expectNear (analyzerFraction (kAnalyzerTopDb), 1.0, 0.0, "0 dBFS is the top of the panel");
        expectNear (analyzerFraction (kAnalyzerFloorDb), 0.0, 0.0, "-96 dBFS is the bottom");
        expectNear (analyzerFraction (-48.0), 0.5, 1e-12, "-48 dBFS is half way");
        expectNear (analyzerFraction (-24.0), 0.75, 1e-12, "-24 dBFS is three quarters up");
        expectNear (analyzerFraction (-72.0), 0.25, 1e-12, "-72 dBFS is one quarter up");
        expectNear (analyzerFraction (12.0), 1.0, 0.0, "above full scale clamps to the top");
        expectNear (analyzerFraction (-400.0), 0.0, 0.0, "the silent floor clamps to the bottom");
        expectNear (analyzerFraction (std::nan ("")), 0.0, 0.0, "a NaN reads as silence, not as a peak");

        double last = -1.0;
        bool monotone = true;
        for (double db = -110.0; db <= 10.0; db += 0.25)
        {
            const double f = analyzerFraction (db);
            monotone = monotone && (f >= last - 1e-15);
            last = f;
        }
        expectTrue (monotone, "the vertical mapping is monotone over its whole range");

        expectTrue (kAnalyzerTopDb > kAnalyzerFloorDb, "the analyzer scale is the right way up");
        expectTrue (kAnalyzerFloorDb < curve::kMeterFloorDb,
                    "the analyzer floor is below the meter's, as intended");
    }

    {
        std::puts ("Audio-thread tap");
        static SpectrumTap tap;
        std::vector<float> l (1024), r (1024), out (1024), outRight (1024);
        const float* ptrs[2] = { l.data(), r.data() };

        expectTrue (! tap.hasData(), "a fresh tap reports no data");
        expectTrue (! tap.readLatest (out.data(), outRight.data(), 256),
                    "a fresh tap refuses to be read");

        for (int i = 0; i < 1024; ++i)
            l[size_t (i)] = r[size_t (i)] = 0.25f;
        tap.push (ptrs, 2, 1024);
        expectTrue (tap.hasData(), "the tap reports data after a push");
        expectTrue (tap.readLatest (out.data(), outRight.data(), 1024),
                    "the tap reads back a full block");
        expectNear (double (out[0]), 0.25, 1e-7, "the tap preserves the left channel");
        expectNear (double (outRight[0]), 0.25, 1e-7, "the tap preserves the right channel");

        for (int i = 0; i < 1024; ++i) { l[size_t (i)] = 0.25f; r[size_t (i)] = -0.25f; }
        tap.push (ptrs, 2, 1024);
        tap.readLatest (out.data(), outRight.data(), 1024);
        expectNear (double (out[0]), 0.25, 1e-7, "opposite polarity keeps its left sample");
        expectNear (double (outRight[0]), -0.25, 1e-7,
                    "opposite polarity keeps its right sample");

        for (int i = 0; i < 1024; ++i) l[size_t (i)] = 0.25f;
        tap.push (ptrs, 1, 1024);
        tap.readLatest (out.data(), outRight.data(), 1024);
        expectNear (double (out[0]), 0.25, 1e-7, "a mono push keeps its level");
        expectNear (double (outRight[0]), 0.25, 1e-7,
                    "a mono push duplicates into the analysis right channel");

        {
            constexpr int size = 4096;
            constexpr double sr = 48000.0;
            constexpr double amp = 0.5;
            const double f = 100.0 * sr / double (size);
            const double sourceDb = spectrum::dbFromAmplitude (amp);
            std::vector<float> left (static_cast<std::size_t> (size));
            std::vector<float> right (static_cast<std::size_t> (size));
            std::vector<float> rightBlock (static_cast<std::size_t> (size));
            std::vector<double> rightPower (
                static_cast<std::size_t> (spectrum::kMaxBins));
            std::vector<double> columns;
            const float* stereo[2] = { left.data(), right.data() };

            auto fill = [&] (double leftScale, double rightScale)
            {
                for (int i = 0; i < size; ++i)
                {
                    const float s = float (amp * std::cos (2.0 * kPi * f * double (i) / sr));
                    left[size_t (i)] = float (leftScale) * s;
                    right[size_t (i)] = float (rightScale) * s;
                }
            };

            auto displayedPeak = [&] (int channels)
            {
                tap.push (stereo, channels, size);
                expectTrue (tap.readLatest (block.data(), rightBlock.data(), size),
                            "the stereo-semantics frame reaches the analyzer");
                spectrum::powerSpectrum (block.data(), size, scratchRe.data(),
                                         scratchIm.data(), power.data());
                spectrum::powerSpectrum (rightBlock.data(), size, scratchRe.data(),
                                         scratchIm.data(), rightPower.data());
                const int bins = size / 2 + 1;
                spectrum::meanChannelPower (power.data(), rightPower.data(), bins,
                                            power.data());
                spectrum::binLevelsDb (power.data(), bins, size, binDb.data());
                columns.assign (966, spectrum::kSilentDb);
                spectrum::columnLevelsDb (binDb.data(), bins, size, sr, 966, 0.0,
                                          columns.data());
                return *std::max_element (columns.begin(), columns.end());
            };

            fill (1.0, 0.0);
            const double mono = displayedPeak (1);
            fill (1.0, 1.0);
            const double dualMono = displayedPeak (2);
            fill (1.0, 0.0);
            const double hardLeft = displayedPeak (2);
            fill (0.0, 1.0);
            const double hardRight = displayedPeak (2);
            fill (1.0, -1.0);
            const double opposite = displayedPeak (2);

            expectNear (mono, sourceDb, 1e-5, "mono displays the source level");
            expectNear (dualMono, sourceDb, 1e-5,
                        "correlated dual mono displays the source level");
            expectNear (hardLeft - mono, spectrum::dbFromAmplitude (std::sqrt (0.5)), 1e-5,
                        "hard-left stereo displays 3.0103 dB below mono");
            expectNear (hardRight - mono, spectrum::dbFromAmplitude (std::sqrt (0.5)), 1e-5,
                        "hard-right stereo displays 3.0103 dB below mono");
            expectNear (opposite, sourceDb, 1e-5,
                        "opposite-polarity stereo displays the source level");

            std::printf ("  stereo semantics at %.2f Hz / %.4f dBFS source:\n"
                         "    mono %.4f dB, dual mono %.4f dB, hard L %.4f dB, "
                         "hard R %.4f dB, opposite %.4f dB\n",
                         f, sourceDb, mono, dualMono, hardLeft, hardRight, opposite);
        }

        for (int i = 0; i < 1024; ++i)
            l[size_t (i)] = (i == 10 ? std::nanf ("") : 0.5f);
        tap.push (ptrs, 1, 1024);
        tap.readLatest (out.data(), outRight.data(), 1024);
        bool finite = true;
        for (int i = 0; i < 1024; ++i)
            finite = finite && std::isfinite (out[size_t (i)])
                            && std::isfinite (outRight[size_t (i)]);
        expectTrue (finite, "a NaN sample is dropped rather than stored");
        expectNear (double (out[10]), 0.0, 0.0, "the dropped sample reads as silence");
        expectNear (double (outRight[10]), 0.0, 0.0,
                    "a dropped mono sample is silent in both analysis channels");

        {
            static SpectrumTap wrapTap;
            std::vector<float> one (1000);
            const float* p1[1] = { one.data() };
            int counter = 0;
            for (int block = 0; block < 40; ++block)
            {
                for (int i = 0; i < 1000; ++i)
                    one[size_t (i)] = float (counter++);
                wrapTap.push (p1, 1, 1000);
            }
            std::vector<float> tail (4096), tailRight (4096);
            expectTrue (wrapTap.readLatest (tail.data(), tailRight.data(), 4096),
                        "the wrapped ring reads back");
            bool ordered = true;
            bool paired = true;
            for (int i = 1; i < 4096; ++i)
            {
                ordered = ordered && (tail[size_t (i)] == tail[size_t (i - 1)] + 1.0f);
                paired = paired && (tail[size_t (i)] == tailRight[size_t (i)]);
            }
            expectTrue (ordered, "the ring wraps without a seam");
            expectTrue (paired, "both analysis channels wrap at the same sample");
            expectNear (double (tail[4095]), double (counter - 1), 0.0,
                        "the tail ends at the most recent sample");
        }

        expectTrue (! tap.readLatest (out.data(), outRight.data(), SpectrumTap::kCapacity + 1),
                    "a read larger than the ring is refused");

        {
            static SpectrumTap stallTap;
            expectTrue (stallTap.writePosition() == 0, "a fresh tap's write position is zero");

            std::vector<float> lch (1024, 0.1f);
            const float* p[1] = { lch.data() };
            stallTap.push (p, 1, 1024);
            const std::uint64_t after1 = stallTap.writePosition();
            expectTrue (after1 == 1024,
                        "writePosition advances by exactly the pushed sample count");

            std::vector<float> outA (256), outARight (256), outB (256), outBRight (256);
            expectTrue (stallTap.readLatest (outA.data(), outARight.data(), 256),
                        "first read succeeds");
            expectTrue (stallTap.readLatest (outB.data(), outBRight.data(), 256),
                        "a second read with no push in between succeeds too");
            expectTrue (stallTap.writePosition() == after1,
                        "writePosition does not move on its own - only push() moves it");
            for (int i = 0; i < 256; ++i)
                expectNear (double (outA[size_t (i)]), double (outB[size_t (i)]), 0.0,
                            "two reads with no push between them see the identical window");

            stallTap.push (p, 1, 512);
            expectTrue (stallTap.writePosition() == after1 + 512,
                        "a real push moves it again, by exactly what was pushed");
        }

        {
            static SpectrumTap raceTap;
            std::atomic<bool> stop { false };
            std::thread writer ([&]
            {
                std::vector<float> big (65536);
                const float* pw[1] = { big.data() };
                std::uint32_t counter = 0;
                while (! stop.load())
                {
                    for (auto& v : big)
                    {
                        v = float (counter);
                        // All 24-bit integers are exactly representable as floats.
                        counter = (counter + 1) & 0xffffffu;
                    }
                    raceTap.push (pw, 1, 65536);
                }
            });

            std::vector<float> frame (8192), frameRight (8192);
            long long whole = 0, torn = 0;
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds (1500);
            while (std::chrono::steady_clock::now() < until)
            {
                if (! raceTap.readLatest (frame.data(), frameRight.data(), 8192))
                    continue;
                bool ok = true;
                for (int i = 1; i < 8192 && ok; ++i)
                {
                    const auto a = std::uint32_t (frame[size_t (i - 1)]);
                    const auto b = std::uint32_t (frame[size_t (i)]);
                    ok = b == ((a + 1) & 0xffffffu)
                         && frame[size_t (i)] == frameRight[size_t (i)];
                }
                (ok ? whole : torn)++;
            }
            stop = true;
            writer.join();

            std::printf ("  tap under a 65536-sample writer: %lld whole frames, %lld torn\n",
                         whole, torn);
            expectTrue (whole > 50, "the reader gets frames at all against a busy writer");
            expectTrue (torn == 0, "no frame reported whole was torn by the writer");
        }
    }

    {
        std::puts ("Temporal averaging");

        {
            const double in[4] = { 4.0, 0.0, 9.0, 0.25 };
            double st[4] = { 1.0, 1.0, 1.0, 1.0 };
            spectrum::averagePower (st, in, 4, 1.0, true);
            for (int k = 0; k < 4; ++k)
                expectNear (st[k], in[k], 0.0, "alpha 1 is passthrough");
        }

        {
            const double in[3] = { 5.0, 6.0, 7.0 };
            double st[3] = { 999.0, 999.0, 999.0 };
            spectrum::averagePower (st, in, 3, 0.01, false);
            for (int k = 0; k < 3; ++k)
                expectNear (st[k], in[k], 0.0, "the first frame seeds rather than blending");
        }

        {
            double st[1] = { 0.0 };
            const double in[1] = { 2.0 };
            spectrum::averagePower (st, in, 1, 0.5, false);
            for (int f = 0; f < 200; ++f)
                spectrum::averagePower (st, in, 1, 0.5, true);
            expectNear (st[0], 2.0, 1e-12, "a constant input averages to itself");
        }

        {
            double st[2] = { 1.0, 1.0 };
            const double bad[2] = { std::nan (""), -1.0 };
            spectrum::averagePower (st, bad, 2, 0.5, true);
            expectTrue (std::isfinite (st[0]) && std::isfinite (st[1]),
                        "a non-finite frame leaves the state finite");

            const double good[2] = { 4.0, 4.0 };
            for (int f = 0; f < 400; ++f)
                spectrum::averagePower (st, good, 2, 0.5, true);
            expectNear (st[0], 4.0, 1e-9, "the state recovers after a NaN frame");
            expectNear (st[1], 4.0, 1e-9, "the state recovers after a negative frame");

            double poisoned[1] = { std::nan ("") };
            const double ok[1] = { 3.0 };
            spectrum::averagePower (poisoned, ok, 1, 0.5, true);
            expectNear (poisoned[0], 3.0, 0.0, "a non-finite STATE is re-seeded, not blended");
        }

        {
            double hi[1] = { 0.0 }, lo[1] = { 8.0 };
            const double in[1] = { 10.0 };
            spectrum::averagePower (hi, in, 1, 4.0, true);
            expectNear (hi[0], 10.0, 0.0, "alpha above 1 clamps to passthrough");
            spectrum::averagePower (lo, in, 1, -3.0, true);
            expectNear (lo[0], 8.0, 0.0, "alpha below 0 clamps to frozen");
        }

        {
            expectNear (spectrum::averagingAlpha (0.0, 60.0), 1.0, 0.0,
                        "a zero averaging time is passthrough");
            expectNear (spectrum::averagingAlpha (-1.0, 60.0), 1.0, 0.0,
                        "a negative averaging time is passthrough");
            expectNear (spectrum::averagingAlpha (0.5, 0.0), 1.0, 0.0,
                        "a zero frame rate is passthrough");
            expectNear (spectrum::averagingAlpha (0.25, 60.0),
                        1.0 - std::exp (-1.0 / 15.0), 1e-15,
                        "alpha follows 1 - exp(-1/(fps*tau))");

            double a30[1] = { 0.0 }, a60[1] = { 0.0 };
            const double one[1] = { 1.0 };
            const double al30 = spectrum::averagingAlpha (0.5, 30.0);
            const double al60 = spectrum::averagingAlpha (0.5, 60.0);
            spectrum::averagePower (a30, one, 1, al30, false);
            spectrum::averagePower (a60, one, 1, al60, false);
            const double zero[1] = { 0.0 };
            for (int f = 0; f < 30; ++f) spectrum::averagePower (a30, zero, 1, al30, true);
            for (int f = 0; f < 60; ++f) spectrum::averagePower (a60, zero, 1, al60, true);
            expectNear (a30[0], a60[0], 1e-3,
                        "one second of decay is one second at either frame rate");

            expectTrue (spectrum::averagingSeconds (2) == 0.0,
                        "Fast asks for no averaging");
            expectTrue (spectrum::averagingSeconds (0) > spectrum::averagingSeconds (1),
                        "Slow averages for longer than Medium");
            expectTrue (spectrum::averagingSeconds (1) > spectrum::averagingSeconds (2),
                        "Medium averages for longer than Fast");
            expectTrue (spectrum::averagingSeconds (99) == spectrum::averagingSeconds (1),
                        "an out-of-range speed index falls back to Medium");
        }

        {
            const double sr = 48000.0;
            const int    N  = 4096;
            const int    bins = N / 2 + 1;
            const int    cols = 893;
            std::vector<double> avg (size_t (bins), 0.0), avgDb (size_t (bins), 0.0);
            std::vector<double> colPlain, colAvg (size_t (cols), spectrum::kSilentDb);

            for (double f : { 100.0, 997.0, 5000.0 })
            {
                fillSine (N, sr, f, 0.25);
                const double plain = peakColumnDb (N, sr, cols, colPlain);

                const double alpha = spectrum::averagingAlpha (spectrum::kAverageSlowSeconds, 60.0);
                bool have = false;
                for (int frame = 0; frame < 300; ++frame)
                {
                    spectrum::powerSpectrum (block.data(), N, scratchRe.data(),
                                             scratchIm.data(), power.data());
                    spectrum::averagePower (avg.data(), power.data(), bins, alpha, have);
                    have = true;
                }
                spectrum::binLevelsDb (avg.data(), bins, N, avgDb.data());
                spectrum::columnLevelsDb (avgDb.data(), bins, N, sr, cols, 0.0, colAvg.data());
                const double got = *std::max_element (colAvg.begin(), colAvg.end());

                expectNear (got, plain, 1e-9,
                            "a steady tone reads the same level through the averager");
                expectNear (got, -12.0412, 0.1,
                            "and that level is still the tone's own");
            }
        }

        {
            const double sr = 48000.0;
            const int    cols = 893;
            const int    fps  = 60;
            const int    hop  = int (sr) / fps;
            const int    frames = 300, measureFrom = 200;

            std::vector<double> avg, avgDb (size_t (spectrum::kMaxBins), 0.0);
            std::vector<double> colDb (size_t (cols), spectrum::kSilentDb);

            std::printf ("        block     tau     scatter   looks   setting\n");

            const double taus[6] = { 0.0, 0.10, 0.30, 0.60, 1.00, 1.50 };
            double scatter[2][6] = {};
            const int sizes[2] = { 1024, 8192 };

            expectTrue (taus[0] == spectrum::kAverageFastSeconds,
                        "the sweep's row 0 is still the shipped Fast");
            expectTrue (taus[2] == spectrum::kAverageMediumSeconds,
                        "the sweep's row 2 is still the shipped Medium");
            expectTrue (taus[4] == spectrum::kAverageSlowSeconds,
                        "the sweep's row 4 is still the shipped Slow");

            for (int si = 0; si < 2; ++si)
            {
                const int N = sizes[si];
                const int bins = N / 2 + 1;

                for (int ti = 0; ti < 6; ++ti)
                {
                    std::uint64_t rngState = 0x9E3779B97F4A7C15ull;
                    auto nextNoise = [&rngState]
                    {
                        rngState ^= rngState << 13;
                        rngState ^= rngState >> 7;
                        rngState ^= rngState << 17;
                        return double (std::int64_t (rngState >> 11)) / 4503599627370496.0 - 1.0;
                    };

                    std::vector<float> stream (size_t (frames * hop + N));
                    for (auto& s : stream) s = float (0.25 * nextNoise());

                    avg.assign (size_t (bins), 0.0);
                    const double alpha = spectrum::averagingAlpha (taus[ti], double (fps));
                    bool have = false;
                    double sum = 0.0;
                    int    taken = 0;

                    for (int frame = 0; frame < frames; ++frame)
                    {
                        std::copy (stream.begin() + frame * hop,
                                   stream.begin() + frame * hop + N, block.begin());
                        spectrum::powerSpectrum (block.data(), N, scratchRe.data(),
                                                 scratchIm.data(), power.data());
                        spectrum::averagePower (avg.data(), power.data(), bins, alpha, have);
                        have = true;

                        if (frame < measureFrom)
                            continue;

                        spectrum::binLevelsDb (avg.data(), bins, N, avgDb.data());
                        spectrum::columnLevelsDb (avgDb.data(), bins, N, sr, cols, 0.0,
                                                  colDb.data());

                        double frameSum = 0.0;
                        int    frameN   = 0;
                        for (int i = 1; i < cols; ++i)
                        {
                            const double f = curve::xToF (double (i), 0.0, double (cols), 0.0);
                            if (f < 200.0 || f > 5000.0)
                                continue;
                            frameSum += std::abs (colDb[size_t (i)] - colDb[size_t (i - 1)]);
                            ++frameN;
                        }
                        if (frameN > 0) { sum += frameSum / double (frameN); ++taken; }
                    }

                    scatter[si][ti] = taken > 0 ? sum / double (taken) : 0.0;

                    const char* which = taus[ti] == spectrum::kAverageFastSeconds   ? "Fast"
                                      : taus[ti] == spectrum::kAverageMediumSeconds ? "Medium"
                                      : taus[ti] == spectrum::kAverageSlowSeconds   ? "Slow"
                                                                                    : "";
                    std::printf ("        %5d   %5.2f s   %8.5f dB   %5.1f   %s\n",
                                 N, taus[ti], scatter[si][ti], taus[ti] * sr / double (N), which);
                }
            }

            for (int si = 0; si < 2; ++si)
                for (int ti = 1; ti < 6; ++ti)
                    expectTrue (scatter[si][ti] <= scatter[si][ti - 1] * 1.05,
                                "a longer average is never a rougher display");

            for (int si = 0; si < 2; ++si)
            {
                expectTrue (scatter[si][2] < scatter[si][0],
                            "Medium is smoother than Fast");
                expectTrue (scatter[si][4] < scatter[si][2],
                            "Slow is smoother than Medium");
            }

            expectTrue (scatter[1][0] > 2.0 * scatter[0][0],
                        "unaveraged, 8192 is more than twice as ragged as 1024");
            expectTrue (scatter[1][0] > 1.0,
                        "unaveraged 8192 scatter is over 1 dB per column");

            expectTrue (scatter[1][2] < 0.50 * scatter[1][0],
                        "Medium at least halves the 8192 scatter");
            expectTrue (scatter[1][4] < 0.25 * scatter[1][0],
                        "Slow at least quarters the 8192 scatter");

            expectTrue (scatter[1][2] < 0.70,
                        "Medium leaves under 0.70 dB of scatter at 8192");
        }

        {
            std::printf ("        settling to within 1 dB of a 20 dB step:\n");
            for (int sp = 0; sp < 3; ++sp)
            {
                const double alpha = spectrum::averagingAlpha (
                                         spectrum::averagingSeconds (sp), 60.0);
                double st[1] = { 1.0 };
                const double lo[1] = { 1.0 }, hi[1] = { 100.0 };
                spectrum::averagePower (st, lo, 1, alpha, false);

                int frames = 0;
                while (frames < 600
                       && 10.0 * std::log10 (100.0 / st[0]) > 1.0)
                {
                    spectrum::averagePower (st, hi, 1, alpha, true);
                    ++frames;
                }
                std::printf ("          %s  %3d frames (%5.0f ms)\n",
                             sp == 0 ? "Slow  " : sp == 1 ? "Medium" : "Fast  ",
                             frames, 1000.0 * double (frames) / 60.0);
                expectTrue (frames < 600, "every setting settles inside 10 seconds");
            }
        }
    }

    {
        std::puts ("Peak hold smoothing");

        const double sr   = 48000.0;
        const int    N     = kMaxSize;
        const int    bins  = N / 2 + 1;
        const int    cols  = 893;
        const int    fps   = 60;
        const int    hop   = int (sr) / fps;
        const int    frames = 400, measureFrom = 300;
        const double medAlpha      = averagingAlpha (kAverageMediumSeconds, double (fps));
        const double fallPerFrame  = kSpeedMediumDbPerSecond / double (fps);
        const int    holdDwellFrames  = int (1.0 * double (fps) + 0.5);
        const double holdFallPerFrame = kHoldFallDbPerSecond / double (fps);

        auto scatterOverBand = [&] (const std::vector<double>& col) -> double
        {
            double sum = 0.0; int n = 0;
            for (int i = 1; i < cols; ++i)
            {
                const double f = curve::xToF (double (i), 0.0, double (cols), 0.0);
                if (f < 300.0 || f > 5000.0) continue;
                sum += std::abs (col[size_t (i)] - col[size_t (i - 1)]);
                ++n;
            }
            return n > 0 ? sum / double (n) : 0.0;
        };

        std::uint64_t rngState = 0xA5A5A5A5DEADBEEFull;
        auto nextNoise = [&rngState]
        {
            rngState ^= rngState << 13;
            rngState ^= rngState >> 7;
            rngState ^= rngState << 17;
            return double (std::int64_t (rngState >> 11)) / 4503599627370496.0 - 1.0;
        };

        std::vector<float> stream (size_t (frames * hop + N));
        for (auto& s : stream) s = float (0.25 * nextNoise());

        std::vector<double> avg (size_t (bins), 0.0), avgDb (size_t (bins), 0.0);
        std::vector<double> rawCol (size_t (cols), kSilentDb), smoothCol (size_t (cols), kSilentDb);
        std::vector<double> tr (size_t (cols), kSilentDb), hold (size_t (cols), kSilentDb);
        std::vector<int>    dwell (size_t (cols), 0);
        std::vector<std::vector<double>> holdSnapshots;

        bool haveAvg = false, haveFrame = false;
        for (int frame = 0; frame < frames; ++frame)
        {
            std::copy (stream.begin() + frame * hop, stream.begin() + frame * hop + N,
                       block.begin());
            powerSpectrum (block.data(), N, scratchRe.data(), scratchIm.data(), power.data());
            averagePower (avg.data(), power.data(), bins, medAlpha, haveAvg);
            haveAvg = true;
            binLevelsDb (avg.data(), bins, N, avgDb.data());
            columnLevelsDb (avgDb.data(), bins, N, sr, cols, 0.0, rawCol.data());
            smoothDb (rawCol.data(), cols, 0, smoothCol.data());

            for (int i = 0; i < cols; ++i)
            {
                tr[size_t (i)] = haveFrame
                    ? traceStep (tr[size_t (i)], smoothCol[size_t (i)], fallPerFrame)
                    : smoothCol[size_t (i)];
                hold[size_t (i)] = holdStep (hold[size_t (i)], tr[size_t (i)],
                                            dwell[size_t (i)], holdDwellFrames,
                                            holdFallPerFrame);
            }
            haveFrame = true;

            if (frame >= measureFrom)
                holdSnapshots.push_back (hold);
        }

        double rawScatter = 0.0;
        for (auto& s : holdSnapshots) rawScatter += scatterOverBand (s);
        rawScatter /= double (holdSnapshots.size());
        std::printf ("        raw hold scatter, 300-5000 Hz, %d snapshots: %.4f dB\n",
                     int (holdSnapshots.size()), rawScatter);
        expectTrue (rawScatter > 0.3,
                    "unsmoothed peak hold has measurable scatter");
        expectNear (rawScatter, 0.6910, 0.02,
                    "raw hold scatter stays within 0.02 dB of baseline");

        const int widths[] = { 0, 1, 2, 3, 5, 8 };
        constexpr int numWidths = int (sizeof (widths) / sizeof (widths[0]));
        double displayScatter[numWidths] = {};
        std::vector<double> maxed (size_t (cols), 0.0), display (size_t (cols), 0.0);

        std::printf ("        half-cols   scatter    reduction\n");
        for (int wi = 0; wi < numWidths; ++wi)
        {
            double sum = 0.0;
            for (auto& s : holdSnapshots)
            {
                runningMaxDb (s.data(), cols, widths[wi], maxed.data());
                smoothDb (maxed.data(), cols, widths[wi], display.data());
                sum += scatterOverBand (display);
            }
            displayScatter[wi] = sum / double (holdSnapshots.size());
            std::printf ("        %7d   %7.4f dB   %5.1f%%\n", widths[wi], displayScatter[wi],
                        100.0 * (1.0 - displayScatter[wi] / rawScatter));
        }

        expectTrue (widths[3] == kHoldDisplayHalfColumns,
                    "the sweep's row 3 is still the shipped half-width");

        for (int wi = 1; wi < numWidths; ++wi)
            expectTrue (displayScatter[wi] <= displayScatter[wi - 1] * 1.05,
                        "a wider window is never a meaningfully rougher display");

        expectTrue (displayScatter[3] < 0.5 * rawScatter,
                    "the shipped width at least halves the raw hold line's scatter");
        expectTrue (displayScatter[0] > 0.9 * rawScatter,
                    "half-columns 0 is passthrough - no width, no smoothing");
        expectNear (displayScatter[3], 0.1022, 0.02,
                    "smoothed hold scatter stays within 0.02 dB of baseline");

        {
            const int n = 21;
            std::vector<double> spike (size_t (n), -80.0);
            spike[size_t (n / 2)] = -10.0;
            std::vector<double> maxedSpike (size_t (n), 0.0), displaySpike (size_t (n), 0.0);
            runningMaxDb (spike.data(), n, kHoldDisplayHalfColumns, maxedSpike.data());
            smoothDb (maxedSpike.data(), n, kHoldDisplayHalfColumns, displaySpike.data());
            for (int i = 0; i < n; ++i)
                expectTrue (displaySpike[size_t (i)] >= spike[size_t (i)] - 1e-9,
                            "max-then-smooth never sits below a synthetic spike");

            std::vector<double> smoothedFirst (size_t (n), 0.0), maxedSecond (size_t (n), 0.0);
            smoothDb (spike.data(), n, kHoldDisplayHalfColumns, smoothedFirst.data());
            runningMaxDb (smoothedFirst.data(), n, kHoldDisplayHalfColumns, maxedSecond.data());
            bool orderMatters = false;
            for (int i = 0; i < n; ++i)
                if (maxedSecond[size_t (i)] < spike[size_t (i)] - 1e-9)
                    orderMatters = true;
            expectTrue (orderMatters,
                        "smooth-then-max CAN understate a peak - the order is load-bearing");

            std::uint64_t rs = 12345ull;
            auto jag = [&rs]
            {
                rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
                return double (std::int64_t (rs >> 11)) / 4503599627370496.0;
            };
            const int m = 200;
            std::vector<double> comb (size_t (m), 0.0), maxedComb (size_t (m), 0.0), dispComb (size_t (m), 0.0);
            for (int i = 0; i < m; ++i)
                comb[size_t (i)] = -96.0 + 90.0 * jag();
            runningMaxDb (comb.data(), m, kHoldDisplayHalfColumns, maxedComb.data());
            smoothDb (maxedComb.data(), m, kHoldDisplayHalfColumns, dispComb.data());
            for (int i = 0; i < m; ++i)
                expectTrue (dispComb[size_t (i)] >= comb[size_t (i)] - 1e-9,
                            "the guarantee holds over a jagged comb, not only a single spike");
        }

        {
            std::vector<double> maxed2 (size_t (cols), 0.0), display2 (size_t (cols), 0.0);
            for (auto& s : holdSnapshots)
            {
                runningMaxDb (s.data(), cols, kHoldDisplayHalfColumns, maxed2.data());
                smoothDb (maxed2.data(), cols, kHoldDisplayHalfColumns, display2.data());
                for (int i = 0; i < cols; ++i)
                    expectTrue (display2[size_t (i)] >= s[size_t (i)] - 1e-9,
                                "the display row never sits below the real hold line either");
            }
        }

        {
            const double in[5] = { 1.0, 2.0, 9.0, 3.0, 1.0 };
            double out[5];
            runningMaxDb (in, 5, 0, out);
            for (int i = 0; i < 5; ++i)
                expectNear (out[i], in[i], 0.0, "halfColumns 0 is passthrough");

            runningMaxDb (in, 5, 1, out);
            const double want1[5] = { 2.0, 9.0, 9.0, 9.0, 3.0 };
            for (int i = 0; i < 5; ++i)
                expectNear (out[i], want1[i], 0.0,
                            "a spike widens by exactly one column each side");

            runningMaxDb (in, 5, 50, out);
            for (int i = 0; i < 5; ++i)
                expectNear (out[i], 9.0, 0.0,
                            "an oversized window just finds the array's own maximum");

            runningMaxDb (in, 5, -3, out);
            for (int i = 0; i < 5; ++i)
                expectNear (out[i], in[i], 0.0,
                            "a negative halfColumns is passthrough, not a crash");
        }

        {
            auto scatterOverWideBand = [&] (const std::vector<double>& col, int cols) -> double
            {
                double sum = 0.0; int n = 0;
                for (int i = 1; i < cols; ++i)
                {
                    const double f = curve::xToF (double (i), 0.0, double (cols), 0.0);
                    if (f < 300.0 || f > 20000.0) continue;
                    sum += std::abs (col[size_t (i)] - col[size_t (i - 1)]);
                    ++n;
                }
                return n > 0 ? sum / double (n) : 0.0;
            };

            const int cols2 = 893;
            const int fps2  = 60;
            const double sr2 = 48000.0;
            const int    hop2 = int (sr2) / fps2;
            const int    frames2 = 400, measureFrom2 = 300;
            const double medAlpha2     = averagingAlpha (kAverageMediumSeconds, double (fps2));
            const double fallPerFrame2 = kSpeedMediumDbPerSecond / double (fps2);
            const int    holdDwellFrames2  = int (1.0 * double (fps2) + 0.5);
            const double holdFallPerFrame2 = kHoldFallDbPerSecond / double (fps2);

            std::printf ("        block     raw scatter   shipped-width scatter   reduction\n");
            const int sizesToCheck[] = { 1024, 2048, 4096, 8192 };
            for (int sizeN : sizesToCheck)
            {
                const int binsN = sizeN / 2 + 1;

                std::uint64_t rngState2 = 0xA5A5A5A5DEADBEEFull ^ std::uint64_t (sizeN);
                auto nextNoise2 = [&rngState2]
                {
                    rngState2 ^= rngState2 << 13;
                    rngState2 ^= rngState2 >> 7;
                    rngState2 ^= rngState2 << 17;
                    return double (std::int64_t (rngState2 >> 11)) / 4503599627370496.0 - 1.0;
                };
                std::vector<float> stream2 (size_t (frames2 * hop2 + sizeN));
                for (auto& s : stream2) s = float (0.25 * nextNoise2());

                std::vector<double> avg2 (size_t (binsN), 0.0), avgDb2 (size_t (binsN), 0.0);
                std::vector<double> rawCol2 (size_t (cols2), kSilentDb);
                std::vector<double> smoothCol2 (size_t (cols2), kSilentDb);
                std::vector<double> tr2 (size_t (cols2), kSilentDb), hold2 (size_t (cols2), kSilentDb);
                std::vector<int>    dwell2 (size_t (cols2), 0);
                std::vector<std::vector<double>> snaps2;

                bool haveAvg2 = false, haveFrame2 = false;
                for (int frame = 0; frame < frames2; ++frame)
                {
                    std::copy (stream2.begin() + frame * hop2, stream2.begin() + frame * hop2 + sizeN,
                               block.begin());
                    powerSpectrum (block.data(), sizeN, scratchRe.data(), scratchIm.data(),
                                   power.data());
                    averagePower (avg2.data(), power.data(), binsN, medAlpha2, haveAvg2);
                    haveAvg2 = true;
                    binLevelsDb (avg2.data(), binsN, sizeN, avgDb2.data());
                    columnLevelsDb (avgDb2.data(), binsN, sizeN, sr2, cols2, 0.0, rawCol2.data());
                    smoothDb (rawCol2.data(), cols2, 0, smoothCol2.data());

                    for (int i = 0; i < cols2; ++i)
                    {
                        tr2[size_t (i)] = haveFrame2
                            ? traceStep (tr2[size_t (i)], smoothCol2[size_t (i)], fallPerFrame2)
                            : smoothCol2[size_t (i)];
                        hold2[size_t (i)] = holdStep (hold2[size_t (i)], tr2[size_t (i)],
                                                      dwell2[size_t (i)], holdDwellFrames2,
                                                      holdFallPerFrame2);
                    }
                    haveFrame2 = true;

                    if (frame >= measureFrom2)
                        snaps2.push_back (hold2);
                }

                double rawScatter2 = 0.0, dispScatter2 = 0.0;
                std::vector<double> maxed2 (size_t (cols2), 0.0), disp2 (size_t (cols2), 0.0);
                for (auto& s : snaps2)
                {
                    rawScatter2 += scatterOverWideBand (s, cols2);
                    runningMaxDb (s.data(), cols2, kHoldDisplayHalfColumns, maxed2.data());
                    smoothDb (maxed2.data(), cols2, kHoldDisplayHalfColumns, disp2.data());
                    dispScatter2 += scatterOverWideBand (disp2, cols2);
                }
                rawScatter2  /= double (snaps2.size());
                dispScatter2 /= double (snaps2.size());

                std::printf ("        %5d     %8.4f dB      %8.4f dB           %5.1f%%\n",
                             sizeN, rawScatter2, dispScatter2,
                             100.0 * (1.0 - dispScatter2 / rawScatter2));

                expectTrue (rawScatter2 > 0.05,
                            "there is a real hold-line comb to measure at every block size");
                expectTrue (dispScatter2 < 0.5 * rawScatter2,
                            "the shipped width at least halves the comb at every block size, "
                            "not only 8192");
            }
        }
    }

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL SPECTRUM CHECKS PASSED"
                                       : "SPECTRUM CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
