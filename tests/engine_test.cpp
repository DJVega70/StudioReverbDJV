// Offline checks for LuxeEngine: stability, decay accuracy, no clicks while sweeping knobs, CPU.
// Build: g++ -O2 -std=c++17 -I../Source engine_test.cpp -o engine_test && ./engine_test
#include "LuxeEngine.h"
#include <chrono>
#include <cstdio>
#include <random>

using vega::LuxeEngine;
using vega::LuxeParams;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; std::printf ("  FAIL: " __VA_ARGS__); std::printf ("\n"); } } while (0)

static bool finite (const std::vector<float>& v) { for (float x : v) if (! std::isfinite (x)) return false; return true; }

// Render: impulse at t=0, return wet-only output (dry off)
static void render (LuxeEngine& e, LuxeParams p, std::vector<float>& L, std::vector<float>& R, int len, bool noise = false, int block = 256)
{
    L.assign ((size_t) len, 0.0f); R.assign ((size_t) len, 0.0f);
    std::mt19937 rng (1);
    std::uniform_real_distribution<float> u (-0.5f, 0.5f);
    if (noise) for (int i = 0; i < len; ++i) { L[(size_t) i] = u (rng); R[(size_t) i] = u (rng); }
    else L[0] = R[0] = 1.0f;
    for (int s = 0; s < len; s += block)
        e.process (L.data() + s, R.data() + s, nullptr, nullptr, std::min (block, len - s), p);
}

static float rmsDb (const std::vector<float>& v, int a, int b)
{
    double acc = 0; for (int i = a; i < b; ++i) acc += (double) v[(size_t) i] * v[(size_t) i];
    return vega::gainToDb ((float) std::sqrt (acc / std::max (1, b - a)));
}

int main()
{
    const double sr = 48000.0;

    std::printf ("1) RT60 accuracy\n");
    for (float decay : { 0.5f, 2.0f, 6.0f })
    {
        LuxeEngine e; e.prepare (sr);
        LuxeParams p; p.dryDb = -60; p.wetDb = 0; p.decay = decay; p.limiter = false; p.lowCut = 20; p.highCut = 20000;
        p.brightness = 1.0f; p.modAmp = 0.0f; p.preDelayMs = 0;
        std::vector<float> L, R;
        const int len = (int) (sr * (decay * 1.5 + 0.5));
        render (e, p, L, R, len);
        const int w = (int) (0.05 * sr);
        const int t1 = (int) (0.2 * sr), t2 = (int) ((0.2 + decay * 0.5) * sr);
        const float slope = (rmsDb (L, t2, t2 + w) - rmsDb (L, t1, t1 + w)) / (decay * 0.5f);   // dB / s
        const float rt60 = -60.0f / slope;
        std::printf ("  decay %.1fs -> measured RT60 %.2fs\n", decay, rt60);
        CHECK (std::abs (rt60 - decay) / decay < 0.2f, "RT60 off for %.1f", decay);
        CHECK (finite (L) && finite (R), "non-finite");
    }

    std::printf ("2) Loudness consistency (noise in, wet RMS) across decay/size\n");
    {
        float lo = 1e9f, hi = -1e9f;
        for (float decay : { 0.4f, 2.0f, 8.0f, 20.0f })
            for (float size : { 0.05f, 0.45f, 0.95f })
            {
                LuxeEngine e; e.prepare (sr);
                LuxeParams p; p.dryDb = -60; p.wetDb = 0; p.decay = decay; p.size = size; p.limiter = false;
                std::vector<float> L, R;
                render (e, p, L, R, (int) (sr * 6), true);
                const float db = rmsDb (L, (int) (sr * 4), (int) (sr * 6)) - vega::gainToDb (0.5f / std::sqrt (3.0f));
                lo = std::min (lo, db); hi = std::max (hi, db);
                std::printf ("  decay %5.1f size %.2f -> wet %+6.1f dB re input\n", decay, size, db);
            }
        CHECK (hi - lo < 14.0f, "loudness spread too wide (%.1f dB)", hi - lo);
        CHECK (hi < 6.0f, "too loud");
    }

    std::printf ("3) Stability: freeze, sustain, max shimmer feedback\n");
    for (int mode : { 1, 2 })
    {
        LuxeEngine e; e.prepare (sr);
        LuxeParams p; p.freeze = mode; p.pitchOn = true; p.pitchFeedback = 1.0f; p.pitchSemis = 12; p.wetGainDb = 12;
        p.limiter = false; p.decay = 20; p.size = 1.0f; p.brightness = 1; p.lowCut = 20; p.highCut = 20000;
        std::vector<float> L, R;
        render (e, p, L, R, (int) (sr * 20), true);
        float peak = 0; for (float x : L) peak = std::max (peak, std::abs (x));
        std::printf ("  freeze mode %d: peak %.2f\n", mode, peak);
        CHECK (finite (L) && peak < 40.0f, "unstable in mode %d", mode);
    }
    {
        LuxeEngine e; e.prepare (sr);
        LuxeParams p; p.pitchOn = true; p.pitchFeedback = 1.0f; p.decay = 20; p.limiter = true; p.dryDb = -60; p.wetDb = 6;
        std::vector<float> L, R;
        render (e, p, L, R, (int) (sr * 20), true);
        float peak = 0; for (float x : L) peak = std::max (peak, std::abs (x));
        std::printf ("  max shimmer + limiter: peak %.3f\n", peak);
        CHECK (peak <= 1.0f, "wet limiter let peaks through (%.2f)", peak);
    }
    {   // freeze holds: tail level after 10 s of frozen silence stays near the start level
        LuxeEngine e; e.prepare (sr);
        LuxeParams p; p.dryDb = -60; p.wetDb = 0; p.limiter = false;
        const int n = (int) (sr * 14);
        std::vector<float> L ((size_t) n, 0.0f), R ((size_t) n, 0.0f);
        std::mt19937 rng (3); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        for (int i = 0; i < (int) (sr * 2); ++i) { L[(size_t) i] = u (rng); R[(size_t) i] = u (rng); }
        for (int s = 0; s < n; s += 256)
        {
            if (s >= (int) (sr * 1.9)) p.freeze = 1;
            e.process (L.data() + s, R.data() + s, nullptr, nullptr, std::min (256, n - s), p);
        }
        const float a = rmsDb (L, (int) (sr * 3), (int) (sr * 4)), b = rmsDb (L, (int) (sr * 12), (int) (sr * 13));
        std::printf ("  freeze hold: %.1f dB -> %.1f dB after 9 s\n", a, b);
        CHECK (std::abs (a - b) < 3.0f && a > -40.0f, "freeze does not hold");
    }

    std::printf ("4) Knob sweeps: no clicks (max sample-to-sample jump on a sine)\n");
    {
        auto sweepTest = [&] (const char* name, auto setter)
        {
            LuxeEngine e; e.prepare (sr);
            LuxeParams p; p.dryDb = -60; p.wetDb = 0; p.limiter = false;
            const int n = (int) (sr * 6), block = 128;
            std::vector<float> L ((size_t) n), R ((size_t) n);
            for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = 0.3f * std::sin (vega::kTwoPi * 220.0f * (float) i / (float) sr);
            float maxJump = 0, prev = 0;
            for (int s = 0; s < n; s += block)
            {
                const float t = (float) s / (float) n;
                setter (p, t, s / block);
                e.process (L.data() + s, R.data() + s, nullptr, nullptr, std::min (block, n - s), p);
                for (int i = s; i < std::min (n, s + block); ++i)
                {
                    if (s > (int) sr) maxJump = std::max (maxJump, std::abs (L[(size_t) i] - prev));
                    prev = L[(size_t) i];
                }
            }
            float peak = 0; for (int i = (int) sr; i < n; ++i) peak = std::max (peak, std::abs (L[(size_t) i]));
            const float ratio = maxJump / std::max (1e-6f, peak);
            std::printf ("  %-22s jump/peak %.3f\n", name, ratio);
            CHECK (ratio < 0.25f && finite (L), "click while sweeping %s", name);
        };
        sweepTest ("size 0->1",          [] (LuxeParams& p, float t, int) { p.size = t; });
        sweepTest ("decay 0.2->20",      [] (LuxeParams& p, float t, int) { p.decay = 0.2f + 19.8f * t; });
        sweepTest ("pre-delay 0->500",   [] (LuxeParams& p, float t, int) { p.preDelayMs = 500 * t; });
        sweepTest ("character 0->1",     [] (LuxeParams& p, float t, int) { p.character = t; });
        sweepTest ("brightness/cuts",    [] (LuxeParams& p, float t, int) { p.brightness = 1 - t; p.lowCut = 20 + 980 * t; p.highCut = 20000 - 18000 * t; });
        sweepTest ("toggles every 0.5s", [] (LuxeParams& p, float, int b) { const bool on = (b / 187) % 2; p.reverbOn = on; p.pitchOn = ! on; p.freeze = on ? 0 : 2; p.hq = on; });
        sweepTest ("wet/dry/width/peak", [] (LuxeParams& p, float t, int) { p.wetDb = -30 + 30 * t; p.width = 2 * t; p.peakGainDb = -18 + 36 * t; p.peakFreq = 200 + 8000 * t; });
    }

    std::printf ("5) Envelope gate / duck with sidechain\n");
    {
        LuxeEngine e; e.prepare (sr);
        LuxeParams p; p.dryDb = -60; p.wetDb = 0; p.envMode = 1; p.sidechain = true; p.scale = -1.0f; p.thresholdDb = -30; p.limiter = false;
        const int n = (int) (sr * 4);
        std::vector<float> L ((size_t) n), R ((size_t) n), sc ((size_t) n, 0.0f);
        std::mt19937 rng (5); std::uniform_real_distribution<float> u (-0.3f, 0.3f);
        for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = u (rng);
        for (int i = (int) (sr * 2); i < (int) (sr * 3); ++i) sc[(size_t) i] = 0.5f * std::sin (vega::kTwoPi * 100.0f * (float) i / (float) sr);   // bass note held 1 s
        for (int s = 0; s < n; s += 256) e.process (L.data() + s, R.data() + s, sc.data() + s, sc.data() + s, std::min (256, n - s), p);
        const float open = rmsDb (L, (int) (sr * 1.5), (int) (sr * 1.9)), ducked = rmsDb (L, (int) (sr * 2.4), (int) (sr * 2.9));
        std::printf ("  duck: %.1f dB -> %.1f dB while sidechain is hot\n", open, ducked);
        CHECK (open - ducked > 20.0f, "ducking not working");
    }

    std::printf ("6) CPU\n");
    {
        LuxeEngine e; e.prepare (sr);
        LuxeParams p; p.pitchOn = true; p.hq = true; p.peakGainDb = 3; p.envMode = 2; p.scale = 0.5f;
        std::vector<float> L, R;
        const int secs = 20;
        auto t0 = std::chrono::steady_clock::now();
        render (e, p, L, R, (int) (sr * secs), true, 512);
        const double el = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  %d s of stereo audio in %.3f s  (%.2f%% of one core, everything on, HQ)\n", secs, el, 100.0 * el / secs);
        CHECK (el / secs < 0.05, "too slow");
    }

    std::printf (failures ? "\n%d FAILURE(S)\n" : "\nALL PASSED\n", failures);
    return failures ? 1 : 0;
}
