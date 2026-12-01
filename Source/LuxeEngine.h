#pragma once
// Vega Productions Reverb — LuxeVerb-style algorithmic engine.
// Plain C++ (no JUCE) so it can be unit-tested on its own.
//
// Signal flow (wet path):
//   input -> wet gain -> input limiter -> pre-delay -> low/high cut
//         -> (+ pitch feedback) -> freeze gate -> diffusion allpasses
//         -> 8-line feedback delay network (modulated, damped, size/character)
//         -> width -> peak EQ -> envelope (gate/duck) -> wet level -> wet limiter
//   output = dry * dryLevel + wet
//
// Everything that can click is smoothed: gains per sample, filters/lengths/feedback at a
// 16-sample control rate with per-sample interpolation. No allocation in process().

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vega
{
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;

inline float dbToGain (float db) { return db <= -59.9f ? 0.0f : std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

/** Exactly linear up to |x| = 2, then a soft knee that never exceeds 4 (keeps the tank bounded). */
inline float softLimit (float x)
{
    const float a = std::abs (x);
    if (a <= 2.0f) return x;
    const float y = std::min ((a - 2.0f) * 0.5f, 3.0f);
    const float t = y * (27.0f + y * y) / (27.0f + 9.0f * y * y);
    return std::copysign (2.0f + 2.0f * t, x);
}

/** Per-sample one-pole smoother. */
struct Smoother
{
    float cur = 0.0f, tgt = 0.0f, coef = 0.0f;
    void setTime (double sr, float ms) { coef = std::exp (-1.0f / (float) (sr * ms * 0.001)); }
    void snap (float v) { cur = tgt = v; }
    float next() { cur = tgt + (cur - tgt) * coef; return cur; }
};

/** Power-of-two circular delay line. Read before push; delays are >= 1 sample. */
class Delay
{
public:
    void allocate (int maxDelay)
    {
        int n = 1;
        while (n < maxDelay + 8) n <<= 1;
        buf.assign ((size_t) n, 0.0f);
        mask = n - 1;
        w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    int capacity() const { return mask - 4; }
    void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
    float readInt (int d) const { return buf[(size_t) ((w - d) & mask)]; }
    float readLinear (float d) const
    {
        const int i = (int) d;
        const float f = d - (float) i;
        const float a = readInt (i), b = readInt (i + 1);
        return a + f * (b - a);
    }
    float readHermite (float d) const   // d >= 2
    {
        const int i = (int) d;
        const float t = d - (float) i;
        const float xm1 = readInt (i - 1), x0 = readInt (i), x1 = readInt (i + 1), x2 = readInt (i + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }
private:
    std::vector<float> buf;
    int mask = 0, w = 0;
};

/** Zero-delay-feedback state variable filter (Cytomic). */
struct Svf
{
    float a1 = 0, a2 = 0, a3 = 0, k = 1.41421356f, ic1 = 0, ic2 = 0;
    void set (float fc, float sr, float q = 0.70710678f)
    {
        const float g = std::tan (kPi * std::clamp (fc, 10.0f, 0.45f * sr) / sr);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void reset() { ic1 = ic2 = 0.0f; }
    float lowpass (float x)  { float lp, hp; tick (x, lp, hp); return lp; }
    float highpass (float x) { float lp, hp; tick (x, lp, hp); return hp; }
    void tick (float x, float& lp, float& hp)
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        lp = v2;
        hp = x - k * v1 - v2;
    }
};

/** RBJ peaking EQ, transposed direct form II. */
struct Peak
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (float fc, float gainDb, float q, float sr)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w0 = kTwoPi * std::clamp (fc, 20.0f, 0.45f * sr) / sr;
        const float alpha = std::sin (w0) / (2.0f * std::max (q, 0.05f));
        const float c = std::cos (w0);
        const float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0;
        b1 = (-2.0f * c) / a0;
        b2 = (1.0f - alpha * A) / a0;
        a1 = (-2.0f * c) / a0;
        a2 = (1.0f - alpha / A) / a0;
    }
    void reset() { z1 = z2 = 0.0f; }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

/** Schroeder allpass diffuser with a fixed integer length. */
struct Allpass
{
    Delay d;
    int len = 1;
    void prepare (int samples) { len = std::max (1, samples); d.allocate (len + 2); }
    void clear() { d.clear(); }
    float process (float x, float g)
    {
        const float delayed = d.readInt (len);
        const float v = x + g * delayed;
        d.push (v);
        return delayed - g * v;
    }
};

/** Two-head crossfading delay pitch shifter (used in the reverb feedback, i.e. shimmer). */
struct PitchShifter
{
    Delay d;
    float phase = 0.0f, win = 2048.0f;
    void prepare (double sr) { win = (float) (0.06 * sr); d.allocate ((int) win + 16); phase = 0.0f; }
    void clear() { d.clear(); phase = 0.0f; }
    float process (float x, float ratio)
    {
        phase += (1.0f - ratio) / win;
        phase -= std::floor (phase);
        float p2 = phase + 0.5f;
        if (p2 >= 1.0f) p2 -= 1.0f;
        const float w1 = 4.0f * phase * (1.0f - phase);
        const float w2 = 4.0f * p2 * (1.0f - p2);
        const float y = d.readLinear (2.0f + phase * win) * w1 + d.readLinear (2.0f + p2 * win) * w2;
        d.push (x);
        return y * 0.85f;
    }
};

//==============================================================================
struct LuxeParams
{
    // INPUT
    float wetGainDb = 0.0f, lowCut = 120.0f, highCut = 9000.0f;
    // REVERB
    bool  reverbOn = true;
    float decay = 2.5f;       // seconds to -60 dB
    float brightness = 0.6f;  // 0..1
    float size = 0.45f;       // 0..1  (0..0.1 plate, 0.1..0.5 acoustic, >0.5 cavernous)
    float diffusion = 0.7f;   // 0..1
    float character = 0.5f;   // 0..1  (0.5 smoothest)
    float preDelayMs = 20.0f;
    float modAmp = 0.3f;      // 0..1
    float modFreq = 0.6f;     // Hz
    int   freeze = 0;         // 0 normal, 1 freeze, 2 sustain
    bool  hq = true;
    // PITCH (feedback / shimmer)
    bool  pitchOn = false;
    float pitchSemis = 12.0f, pitchFeedback = 0.4f;   // 0..1
    // OUTPUT
    float dryDb = 0.0f, wetDb = -6.0f, width = 1.25f;
    float peakFreq = 3000.0f, peakGainDb = 0.0f, peakQ = 1.0f;
    bool  limiter = true;
    // ENVELOPE
    int   envMode = 0;        // 0 off, 1 wet, 2 decay
    bool  sidechain = false;
    float thresholdDb = -24.0f, scale = 0.0f;   // scale > 0 gate, < 0 duck
    float attackMs = 1.0f, releaseMs = 250.0f;
};

class LuxeEngine
{
public:
    static constexpr int N = 8;   // delay lines in the tank
    static constexpr int K = 16;  // control-rate block

    // Read by the editor (any thread)
    std::atomic<float> meterEnvDb { -100.0f }, meterEnvFactor { 1.0f };
    std::atomic<bool>  inputLimiting { false };

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;

        const int maxPre = (int) (0.51 * sr) + 4;
        preL.allocate (maxPre); preR.allocate (maxPre);

        static constexpr float apMsL[] { 4.77f, 3.59f, 12.73f, 9.31f };
        static constexpr float apMsR[] { 4.93f, 3.37f, 13.21f, 8.89f };
        for (int k = 0; k < 4; ++k)
        {
            apL[(size_t) k].prepare ((int) (apMsL[k] * 0.001f * sr));
            apR[(size_t) k].prepare ((int) (apMsR[k] * 0.001f * sr));
        }

        maxLen = 0.48f * sr;
        maxMod = 0.004f * sr;
        for (auto& l : lines) l.allocate ((int) (maxLen + maxMod) + 8);

        shifter.prepare (sampleRate);

        const float ms = 25.0f;
        for (auto* s : { &wetInS, &dryS, &wetS, &widthS, &rvMixS, &pitchFbS, &inGateS })
            s->setTime (sampleRate, ms);
        envFS.setTime (sampleRate, 4.0f);

        chunkCoefFast = 1.0f - std::exp (-(float) K / (sr * 0.04f));   // ~40 ms
        chunkCoefSlow = 1.0f - std::exp (-(float) K / (sr * 0.15f));   // ~150 ms (size, pre-delay glide)
        limRel  = std::exp (-1.0f / (sr * 0.12f));
        wlimRel = std::exp (-1.0f / (sr * 0.08f));
        envHpA  = 1.0f - std::exp (-kTwoPi * 80.0f / sr);
        pitchHpA = 1.0f - std::exp (-kTwoPi * 150.0f / sr);
        pitchLpA = 1.0f - std::exp (-kTwoPi * 7000.0f / sr);

        reset();
    }

    void reset()
    {
        preL.clear(); preR.clear();
        for (auto& a : apL) a.clear();
        for (auto& a : apR) a.clear();
        for (auto& l : lines) l.clear();
        shifter.clear();
        hpInL.reset(); hpInR.reset(); lpInL.reset(); lpInR.reset();
        peakL.reset(); peakR.reset();
        dampState.fill (0.0f); hpState.fill (0.0f);
        pitchOut = 0.0f; pitchHpState = 0.0f; pitchLpState = 0.0f;
        limEnv = wlimEnv = 0.0f; env = 0.0f; envHpState = 0.0f;
        for (int i = 0; i < N; ++i) lfoPhase[(size_t) i] = kTwoPi * (float) i / (float) N;
        fresh = true;
    }

    double tailSeconds (const LuxeParams& p) const
    {
        return p.freeze != 0 ? 30.0 : (double) p.decay * 1.2 + p.preDelayMs * 0.001 + (p.pitchOn ? 2.0 : 0.0);
    }

    /** In-place stereo processing. scL/scR may be null (no sidechain). */
    void process (float* L, float* R, const float* scL, const float* scR, int n, const LuxeParams& p)
    {
        if (fresh) snapTo (p);

        bool limitedThisBlock = false;
        float envPeak = 0.0f;

        for (int start = 0; start < n; start += K)
        {
            const int m = std::min (K, n - start);
            control (p, m);
            const float invM = 1.0f / (float) m;

            std::array<float, N> lenStep, gStep, lfoStep;
            for (int i = 0; i < N; ++i)
            {
                lenStep[(size_t) i] = (lenTarget[(size_t) i] - lenCur[(size_t) i]) * invM;
                gStep[(size_t) i]   = (gTarget[(size_t) i] - gCur[(size_t) i]) * invM;
                lfoStep[(size_t) i] = (lfoTarget[(size_t) i] - lfoCur[(size_t) i]) * invM;
            }
            const float preStep = (preTarget - preCur) * invM;

            for (int s = start; s < start + m; ++s)
            {
                const float inL = L[s], inR = R[s];

                // ---- envelope follower (dry input or sidechain)
                {
                    float src = (p.sidechain && scL != nullptr) ? 0.5f * (scL[s] + (scR ? scR[s] : scL[s]))
                                                                : 0.5f * (inL + inR);
                    envHpState += envHpA * (src - envHpState);
                    const float a = std::abs (src - envHpState);
                    env += (a > env ? envAtk : envRel) * (a - env);
                    envPeak = std::max (envPeak, env);
                }

                // ---- input gain + limiter
                const float wg = wetInS.next();
                float xL = inL * wg, xR = inR * wg;
                const float pk = std::max (std::abs (xL), std::abs (xR));
                limEnv = pk > limEnv ? pk : limEnv * limRel;
                if (limEnv > 1.0f) { const float g = 1.0f / limEnv; xL *= g; xR *= g; limitedThisBlock = true; }

                // ---- pre-delay (glides smoothly)
                preCur += preStep;
                float yL = preL.readLinear (preCur), yR = preR.readLinear (preCur);
                preL.push (xL); preR.push (xR);

                // ---- input low / high cut
                yL = lpInL.lowpass (hpInL.highpass (yL));
                yR = lpInR.lowpass (hpInR.highpass (yR));

                // ---- pitch feedback (shimmer) re-enters with the input
                const float fb = pitchOut * pitchFbS.next();
                const float gate = inGateS.next();
                float tL = (yL + fb) * gate, tR = (yR + fb) * gate;

                // ---- diffusion
                for (auto& a : apL) tL = a.process (tL, diffG);
                for (auto& a : apR) tR = a.process (tR, diffG);

                // ---- feedback delay network
                std::array<float, N> x;
                float sum = 0.0f;
                for (int i = 0; i < N; ++i)
                {
                    lenCur[(size_t) i] += lenStep[(size_t) i];
                    gCur[(size_t) i]   += gStep[(size_t) i];
                    lfoCur[(size_t) i] += lfoStep[(size_t) i];
                    const float d = std::clamp (lenCur[(size_t) i] + modDepth[(size_t) i] * lfoCur[(size_t) i], 3.0f, maxLen + maxMod);
                    float v = hq ? lines[(size_t) i].readHermite (d) : lines[(size_t) i].readLinear (d);
                    tapOut[(size_t) i] = v;
                    dampState[(size_t) i] += dampA * (v - dampState[(size_t) i]);   // brightness
                    v = dampState[(size_t) i];
                    hpState[(size_t) i] += loopHpA * (v - hpState[(size_t) i]);      // low cut in the loop
                    v = (v - hpState[(size_t) i]) * gCur[(size_t) i];
                    x[(size_t) i] = v;
                    sum += v;
                }
                const float h = sum * (2.0f / (float) N);
                for (int i = 0; i < N; ++i)
                {
                    const float inj = (i & 1) ? tR : tL;
                    const float sign = (i & 2) ? -1.0f : 1.0f;
                    lines[(size_t) i].push (softLimit (x[(size_t) i] - h + inj * sign * injGain));
                }

                float wL = 0.5f * (tapOut[0] - tapOut[2] + tapOut[4] - tapOut[6]);
                float wR = 0.5f * (tapOut[1] - tapOut[3] + tapOut[5] - tapOut[7]);

                // ---- reverb section on/off (crossfade to the pre-delayed, filtered input)
                const float rv = rvMixS.next();
                wL = rv * wL + (1.0f - rv) * (yL + fb);
                wR = rv * wR + (1.0f - rv) * (yR + fb);

                // ---- pitch shifter feeds the next sample
                {
                    float mono = 0.5f * (wL + wR);
                    pitchHpState += pitchHpA * (mono - pitchHpState);
                    mono -= pitchHpState;
                    pitchLpState += pitchLpA * (mono - pitchLpState);
                    pitchOut = shifter.process (pitchLpState, pitchRatio);
                }

                // ---- width (M/S)
                const float wd = widthS.next();
                const float mid = 0.5f * (wL + wR), side = 0.5f * (wL - wR) * wd;
                wL = mid + side; wR = mid - side;

                // ---- peak EQ
                if (peakActive) { wL = peakL.process (wL); wR = peakR.process (wR); }

                // ---- envelope (gate / duck) on the wet level
                const float ef = envFS.next();
                const float wetLevel = wetS.next() * (p.envMode == 1 ? ef : 1.0f);
                wL *= wetLevel; wR *= wetLevel;

                // ---- wet limiter
                if (p.limiter)
                {
                    const float wp = std::max (std::abs (wL), std::abs (wR));
                    wlimEnv = wp > wlimEnv ? wp : wlimEnv * wlimRel;
                    if (wlimEnv > 0.98f) { const float g = 0.98f / wlimEnv; wL *= g; wR *= g; }
                }

                const float dg = dryS.next();
                L[s] = inL * dg + wL;
                R[s] = inR * dg + wR;
            }

            // envelope result for the next chunk
            lastEnvLevel = env;
        }

        inputLimiting.store (limitedThisBlock);
        const float edb = gainToDb (envPeak);
        float prev = meterEnvDb.load();
        while (prev < edb && ! meterEnvDb.compare_exchange_weak (prev, edb)) {}
        meterEnvFactor.store (envFS.cur);
    }

private:
    void snapTo (const LuxeParams& p)
    {
        fresh = false;
        sizeC = p.size; charC = p.character; decayC = p.decay; brightC = p.brightness;
        lowC = p.lowCut; highC = p.highCut; modAmpC = p.modAmp; diffC = p.diffusion;
        peakFC = p.peakFreq; peakGC = p.peakGainDb; peakQC = p.peakQ;
        preC = p.preDelayMs;
        wetInS.snap (dbToGain (p.wetGainDb));
        dryS.snap (dbToGain (p.dryDb));
        wetS.snap (dbToGain (p.wetDb));
        widthS.snap (p.width);
        rvMixS.snap (p.reverbOn ? 1.0f : 0.0f);
        pitchFbS.snap (p.pitchOn ? p.pitchFeedback * 0.9f : 0.0f);
        inGateS.snap (p.freeze == 1 ? 0.0f : 1.0f);
        envFS.snap (1.0f);
        computeTargets (p, 1);
        lenCur = lenTarget; gCur = gTarget; lfoCur = lfoTarget;
        preCur = preTarget;
    }

    void control (const LuxeParams& p, int m)
    {
        auto glide = [] (float& v, float t, float c) { v += (t - v) * c; };
        glide (sizeC, p.size, chunkCoefSlow);
        glide (charC, p.character, chunkCoefSlow);
        glide (preC, p.preDelayMs, chunkCoefSlow);
        glide (decayC, p.decay, chunkCoefFast);
        glide (brightC, p.brightness, chunkCoefFast);
        glide (lowC, p.lowCut, chunkCoefFast);
        glide (highC, p.highCut, chunkCoefFast);
        glide (modAmpC, p.modAmp, chunkCoefFast);
        glide (diffC, p.diffusion, chunkCoefFast);
        glide (peakFC, p.peakFreq, chunkCoefFast);
        glide (peakGC, p.peakGainDb, chunkCoefFast);
        glide (peakQC, p.peakQ, chunkCoefFast);

        wetInS.tgt = dbToGain (p.wetGainDb);
        dryS.tgt   = dbToGain (p.dryDb);
        wetS.tgt   = dbToGain (p.wetDb);
        widthS.tgt = p.width;
        rvMixS.tgt = p.reverbOn ? 1.0f : 0.0f;
        pitchFbS.tgt = p.pitchOn ? p.pitchFeedback * 0.9f : 0.0f;
        inGateS.tgt  = p.freeze == 1 ? 0.0f : 1.0f;

        // envelope -> factor
        envAtk = 1.0f - std::exp (-1.0f / (sr * std::max (0.05f, p.attackMs) * 0.001f));
        envRel = 1.0f - std::exp (-1.0f / (sr * std::max (5.0f, p.releaseMs) * 0.001f));
        float f = 1.0f;
        if (p.envMode != 0 && std::abs (p.scale) > 1.0e-4f)
        {
            const float amt = std::clamp ((gainToDb (lastEnvLevel) - p.thresholdDb) / 12.0f, 0.0f, 1.0f);
            f = p.scale > 0.0f ? (1.0f - p.scale) + p.scale * amt     // gate: open above threshold
                               : 1.0f + p.scale * amt;                // duck: dip above threshold
        }
        envFS.tgt = f;
        envDecayFactor = p.envMode == 2 ? std::max (0.03f, envFS.cur) : 1.0f;

        computeTargets (p, m);
    }

    void computeTargets (const LuxeParams& p, int m)
    {
        hq = p.hq;

        // line lengths from size + character
        const float meanMs = 4.0f * std::pow (50.0f, std::clamp (sizeC, 0.0f, 1.0f));
        const float spread = 0.05f + 1.6f * std::clamp (charC, 0.0f, 1.0f);
        static constexpr float jitter[N] { 1.000f, 0.973f, 1.031f, 0.989f, 1.017f, 0.962f, 1.043f, 1.008f };
        static constexpr int order[N] { 0, 5, 2, 7, 4, 1, 6, 3 };   // interleave L/R lines across the spread
        const float meanS = meanMs * 0.001f * sr;
        for (int i = 0; i < N; ++i)
        {
            const float pos = (float) order[i] / (float) (N - 1) - 0.5f;
            lenTarget[(size_t) i] = std::clamp (meanS * std::exp (spread * pos) * jitter[i], 8.0f, maxLen);
        }

        // feedback gains from decay (and envelope in Decay mode)
        const float dec = std::max (0.05f, decayC * envDecayFactor);
        float gSq = 0.0f;
        for (int i = 0; i < N; ++i)
        {
            const float g = p.freeze != 0 ? 1.0f : std::pow (10.0f, -3.0f * lenTarget[(size_t) i] / (sr * dec));
            gTarget[(size_t) i] = g;
            gSq += g * g;
        }
        gSq /= (float) N;
        // keep tail loudness roughly constant across decay/size settings
        injGain = 1.2f * std::pow (std::max (0.004f, 1.0f - gSq), 0.25f);

        // modulation
        const float depthMax = modAmpC * 0.0025f * sr;
        for (int i = 0; i < N; ++i)
        {
            modDepth[(size_t) i] = std::min (depthMax, 0.3f * lenTarget[(size_t) i]);
            lfoPhase[(size_t) i] += kTwoPi * p.modFreq * (1.0f + 0.071f * (float) i) * (float) m / sr;
            if (lfoPhase[(size_t) i] > kTwoPi) lfoPhase[(size_t) i] -= kTwoPi;
            lfoTarget[(size_t) i] = std::sin (lfoPhase[(size_t) i]);
        }

        // in-loop filters
        const float b = std::clamp (brightC, 0.0f, 1.0f);
        const bool frozen = p.freeze != 0;   // frozen tank must be lossless
        dampA = (b >= 0.999f || frozen) ? 1.0f : 1.0f - std::exp (-kTwoPi * 700.0f * std::pow (28.0f, b) / sr);
        loopHpA = 1.0f - std::exp (-kTwoPi * (frozen ? 5.0f : std::max (15.0f, lowC * 0.5f)) / sr);

        diffG = 0.72f * std::clamp (diffC, 0.0f, 1.0f);

        hpInL.set (lowC, sr); hpInR.set (lowC, sr);
        lpInL.set (highC, sr); lpInR.set (highC, sr);

        preTarget = std::clamp (preC * 0.001f * sr, 1.0f, 0.5f * sr);

        peakActive = std::abs (peakGC) > 0.05f;
        if (peakActive) { peakL.set (peakFC, peakGC, peakQC, sr); peakR.set (peakFC, peakGC, peakQC, sr); }

        pitchRatio = std::pow (2.0f, p.pitchSemis / 12.0f);
    }

    float sr = 48000.0f, maxLen = 1000.0f, maxMod = 100.0f;
    bool fresh = true, hq = true, peakActive = false;

    Delay preL, preR;
    std::array<Allpass, 4> apL, apR;
    std::array<Delay, N> lines;
    PitchShifter shifter;
    Svf hpInL, hpInR, lpInL, lpInR;
    Peak peakL, peakR;

    std::array<float, N> lenCur {}, lenTarget {}, gCur {}, gTarget {}, lfoCur {}, lfoTarget {}, lfoPhase {}, modDepth {};
    std::array<float, N> dampState {}, hpState {}, tapOut {};
    float preCur = 1.0f, preTarget = 1.0f;
    float dampA = 1.0f, loopHpA = 0.0f, diffG = 0.5f, injGain = 0.1f, pitchRatio = 1.0f;

    float sizeC = 0.45f, charC = 0.5f, decayC = 2.5f, brightC = 0.6f, lowC = 120.0f, highC = 9000.0f;
    float modAmpC = 0.3f, diffC = 0.7f, preC = 20.0f, peakFC = 3000.0f, peakGC = 0.0f, peakQC = 1.0f;
    float chunkCoefFast = 0.1f, chunkCoefSlow = 0.05f;

    Smoother wetInS, dryS, wetS, widthS, rvMixS, pitchFbS, inGateS, envFS;

    float limEnv = 0.0f, limRel = 0.999f, wlimEnv = 0.0f, wlimRel = 0.999f;
    float env = 0.0f, envAtk = 0.5f, envRel = 0.001f, envHpA = 0.01f, envHpState = 0.0f;
    float lastEnvLevel = 0.0f, envDecayFactor = 1.0f;
    float pitchOut = 0.0f, pitchHpA = 0.02f, pitchLpA = 0.5f, pitchHpState = 0.0f, pitchLpState = 0.0f;
};

} // namespace vega
