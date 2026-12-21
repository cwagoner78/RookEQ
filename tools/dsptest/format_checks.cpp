#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "plugin/ValueFormat.h"

namespace
{
int checks = 0;
int failures = 0;

void expect (const std::string& got, const std::string& want, const std::string& tag)
{
    ++checks;
    if (got != want)
    {
        ++failures;
        std::printf ("FAIL %-28s got \"%s\", want \"%s\"\n", tag.c_str(), got.c_str(), want.c_str());
    }
}

void freq (double hz, const std::string& want)
{
    expect (rookeq::format::frequency (hz), want, "freq " + std::to_string (hz));
}

void db (double v, const std::string& want)
{
    expect (rookeq::format::decibels (v), want, "dB " + std::to_string (v));
}

void signedDb (double v, const std::string& want)
{
    expect (rookeq::format::signedDecibels (v), want, "signed dB " + std::to_string (v));
}

void qq (double v, const std::string& want)
{
    expect (rookeq::format::q (v), want, "Q " + std::to_string (v));
}

void ms (double v, const std::string& want)
{
    expect (rookeq::format::milliseconds (v), want, "ms " + std::to_string (v));
}
}

int main()
{
    freq (10.0,      "10.000");
    freq (20.0,      "20.000");
    freq (99.999,    "99.999");
    freq (100.0,     "100.00");
    freq (440.0,     "440.00");
    freq (1000.0,    "1000.0");
    freq (5000.0,    "5000.0");
    freq (10000.0,   "10000");
    freq (16000.0,   "16000");
    freq (20000.0,   "20000");
    freq (30000.0,   "30000");

    for (double f : { 10.0, 37.4, 99.9, 100.0, 523.25, 999.9, 1000.0, 4321.5,
                      9999.0, 10000.0, 12345.0, 30000.0 })
    {
        const auto s = rookeq::format::frequency (f);
        std::string digits;
        for (char c : s)
            if (c >= '0' && c <= '9')
                digits += c;
        expect (std::to_string (digits.size()), "5", "freq width " + s);
    }

    freq (999.999,   "1000.0");
    freq (99.9999,   "100.00");
    freq (9999.96,   "10000");

    freq (1000.04,   "1000.0");
    freq (1000.06,   "1000.1");
    freq (440.004,   "440.00");
    freq (440.006,   "440.01");
    freq (16000.4,   "16000");
    freq (16000.6,   "16001");

    db (-96.0,  "-96.0");
    db (-6.0,   "-6.0");
    db (0.0,    "0.0");
    db (1.0,    "1.0");
    db (24.0,   "24.0");
    db (-72.0,  "-72.0");

    db (6.04,   "6.0");
    db (6.06,   "6.1");
    db (-6.04,  "-6.0");
    db (-6.06,  "-6.1");
    db (0.94,   "0.9");
    db (0.96,   "1.0");

    db (-0.04,  "0.0");
    db (-0.001, "0.0");

    signedDb (-6.0, "-6.0");
    signedDb (0.0, "0.0");
    signedDb (-0.04, "0.0");
    signedDb (6.0, "+6.0");

    qq (1.0,    "1.00");
    qq (40.0,   "40.00");
    qq (1.414,  "1.41");
    qq (1.415,  "1.42");
    qq (0.707,  "0.707");
    qq (0.025,  "0.025");
    qq (0.9996, "1.00");
    qq (0.0,    "0.000");

    ms (0.1,     "0.10");
    ms (1.0,     "1.00");
    ms (9.99,    "9.99");
    ms (10.0,    "10.0");
    ms (99.9,    "99.9");
    ms (100.0,   "100");
    ms (1000.0,  "1000");

    ms (9.996,   "10.0");
    ms (99.96,   "100");

    ms (5.004,   "5.00");
    ms (5.006,   "5.01");
    ms (50.04,   "50.0");
    ms (50.06,   "50.1");

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    expect (rookeq::format::frequency (nan), "-", "freq nan");
    expect (rookeq::format::decibels (inf), "-", "dB inf");
    expect (rookeq::format::signedDecibels (inf), "-", "signed dB inf");
    expect (rookeq::format::q (-inf), "-", "Q -inf");
    expect (rookeq::format::milliseconds (nan), "-", "ms nan");

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL FORMAT CHECKS PASSED" : "FORMAT CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
