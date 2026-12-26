// ============================================================================
// Source/DSP/MasterLimiter.h
// V2.0.0 Hybrid ADAA1 Soft/Hard Clipper + True-Peak Lookahead Stereo Limiter
//
// Combines the strengths of:
//   - SYNTH/LimiterClipper.h      : ADAA1 anti-aliased clipping
//   - Wavetable/ZeroLatencyLimiter: NaN/Inf guard, stereo link, soft knee
//   - MITOSIS/MasterOutputStage   : 2.0 ms lookahead + smooth attack/release
//
// Pure C++20 header-only, RT-safe (zero audio-thread allocations), 44.1-192 kHz.
// ============================================================================
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

class MasterLimiter
{
public:
    enum Mode : int
    {
        ModeLimit  = 0,  // Transparent limiter only
        ModeClip   = 1,  // ADAA1 soft/hard clipper only (zero latency)
        ModeHybrid = 2   // ADAA1 clipper -> limiter (catches ISPs & heavy peaks)
    };

    struct Params
    {
        bool  enabled       = true;
        int   mode          = ModeHybrid;
        bool  useLookahead  = true;   // false = 0 ms, true = 2 ms (PDC reported)
        bool  useTruePeak   = true;   // 4x ISP detector
        float driveDb       = 0.0f;   // -12 .. +24 dB
        float ceilingDb     = -0.1f;  // -36 .. 0 dB
        float clipKnee      = 0.3f;   // 0.0 (hard) .. 1.0 (smooth quadratic)
        float stereoLink    = 1.0f;   // 0.0 (dual-mono) .. 1.0 (linked)
        float releaseMs     = 60.0f;  // 5 .. 500 ms
        bool  autoRelease   = true;   // Program-dependent dual-stage release
    };

    MasterLimiter()
    {
        buildSincKernels();
    }

    void prepare(double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = (newSampleRate > 1000.0) ? newSampleRate : 44100.0;

        // 2.0 ms lookahead (e.g. 96 @ 48 kHz, 384 @ 192 kHz)
        lookaheadSamples = std::max(16, static_cast<int>(std::lround(sampleRate * 0.002)));
        const int ringCap = nextPowerOfTwo(lookaheadSamples + kSincTaps + 16);
        ringMask = ringCap - 1;

        for (int ch = 0; ch < 2; ++ch)
        {
            audioRing[static_cast<size_t>(ch)].assign(static_cast<size_t>(ringCap), 0.0f);
            histRing[static_cast<size_t>(ch)].assign(static_cast<size_t>(kSincTaps), 0.0f);
        }

        // Sliding-window minimum circular deque (pre-allocated, zero alloc in process)
        dequeCap = nextPowerOfTwo(lookaheadSamples + 8);
        dequeMask = dequeCap - 1;
        dequeIdx.assign(static_cast<size_t>(dequeCap), 0);
        dequeVal.assign(static_cast<size_t>(dequeCap), 1.0f);

        // Moving-average attack smoother of length lookaheadSamples
        avgRing.assign(static_cast<size_t>(dequeCap), 1.0f);

        // Smoothing coefficients
        paramSmoothCoef = 1.0f - std::exp(-1.0f / std::max(1.0f, static_cast<float>(sampleRate * 0.005)));
        fastRelCoef     = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sampleRate * 0.015)));
        slowRelCoef     = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sampleRate * 0.180)));
        relEnvCoef      = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sampleRate * 0.050)));

        updateUserReleaseCoef(params.releaseMs);
        reset();
    }

    void reset() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill(audioRing[static_cast<size_t>(ch)].begin(), audioRing[static_cast<size_t>(ch)].end(), 0.0f);
            std::fill(histRing[static_cast<size_t>(ch)].begin(), histRing[static_cast<size_t>(ch)].end(), 0.0f);
            prevClipIn[static_cast<size_t>(ch)] = 0.0f;
            hermiteHist[static_cast<size_t>(ch)].fill(0.0f);
        }

        writePos = 0;
        histPos = 0;
        sampleCounter = 0;
        dequeHead = 0;
        dequeTail = 0;
        std::fill(avgRing.begin(), avgRing.end(), 1.0f);
        avgPos = 0;
        avgSum = static_cast<double>(lookaheadSamples);

        smoothedDriveLin = dbToLin(params.driveDb);
        smoothedCeilLin  = std::max(1.0e-4f, dbToLin(params.ceilingDb));
        smoothedKnee     = std::clamp(params.clipKnee, 0.0f, 1.0f);

        envL = 1.0f;
        envR = 1.0f;
        envSlowL = 1.0f;
        envSlowR = 1.0f;
        sustainedGrL = 0.0f;
        sustainedGrR = 0.0f;

        blockGrDb.store(0.0f, std::memory_order_relaxed);
    }

    void setParams(const Params& p) noexcept
    {
        params.enabled      = p.enabled;
        params.mode         = std::clamp(p.mode, 0, 2);
        params.useLookahead = p.useLookahead;
        params.useTruePeak  = p.useTruePeak;
        params.driveDb      = std::isfinite(p.driveDb) ? std::clamp(p.driveDb, -12.0f, 24.0f) : 0.0f;
        params.ceilingDb    = std::isfinite(p.ceilingDb) ? std::clamp(p.ceilingDb, -36.0f, 0.0f) : -0.1f;
        params.clipKnee     = std::isfinite(p.clipKnee) ? std::clamp(p.clipKnee, 0.0f, 1.0f) : 0.3f;
        params.stereoLink   = std::isfinite(p.stereoLink) ? std::clamp(p.stereoLink, 0.0f, 1.0f) : 1.0f;
        params.autoRelease  = p.autoRelease;

        const float clampedRel = std::isfinite(p.releaseMs) ? std::clamp(p.releaseMs, 5.0f, 500.0f) : 60.0f;
        if (std::abs(clampedRel - params.releaseMs) > 0.1f)
            updateUserReleaseCoef(clampedRel);
        params.releaseMs = clampedRel;
    }

    int getLatencySamples() const noexcept
    {
        if (!params.enabled || params.mode == ModeClip || !params.useLookahead)
            return 0;
        return lookaheadSamples + kSincCenter - 1;
    }

    int getMaxLookaheadSamples() const noexcept
    {
        return lookaheadSamples + kSincCenter - 1;
    }

    float getBlockGainReductionDb() const noexcept
    {
        return blockGrDb.load(std::memory_order_relaxed);
    }

    void process(float* const* channels, int numChannels, int numSamples) noexcept
    {
        if (channels == nullptr || numChannels <= 0 || numSamples <= 0)
            return;

        float* ch0 = channels[0];
        float* ch1 = (numChannels > 1) ? channels[1] : nullptr;

        if (!params.enabled)
        {
            // Keep clip history & ring clean on bypass
            if (numSamples > 0)
            {
                const float lastL = sanitize(ch0[numSamples - 1]);
                const float lastR = (ch1 != nullptr) ? sanitize(ch1[numSamples - 1]) : lastL;
                prevClipIn[0] = std::clamp(lastL, -kHardGuard, kHardGuard);
                prevClipIn[1] = std::clamp(lastR, -kHardGuard, kHardGuard);
            }
            blockGrDb.store(0.0f, std::memory_order_relaxed);
            return;
        }

        const float targetDriveLin = dbToLin(params.driveDb);
        const float targetCeilLin  = std::max(1.0e-4f, dbToLin(params.ceilingDb));
        const float targetKnee     = params.clipKnee;
        const float link           = params.stereoLink;
        const bool  doClip         = (params.mode == ModeClip || params.mode == ModeHybrid);
        const bool  doLimit        = (params.mode == ModeLimit || params.mode == ModeHybrid);
        const bool  doLookahead    = doLimit && params.useLookahead && (lookaheadSamples > 0) && (ringMask > 0);
        const bool  doTp           = params.useTruePeak;
        const bool  doAutoRel      = params.autoRelease;
        const float pAlpha         = paramSmoothCoef;

        float blockMinGain = 1.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            smoothedDriveLin += pAlpha * (targetDriveLin - smoothedDriveLin);
            smoothedCeilLin  += pAlpha * (targetCeilLin  - smoothedCeilLin);
            smoothedKnee     += pAlpha * (targetKnee     - smoothedKnee);
            const float ceilVal = std::max(1.0e-4f, smoothedCeilLin);

            // Guard against NaN / +/-Inf before applying drive
            float sL = sanitize(ch0[i]) * smoothedDriveLin;
            float sR = (ch1 != nullptr) ? (sanitize(ch1[i]) * smoothedDriveLin) : sL;
            sL = std::clamp(sanitize(sL), -kHardGuard, kHardGuard);
            sR = std::clamp(sanitize(sR), -kHardGuard, kHardGuard);

            // Stage 1: ADAA1 Soft/Hard Clipper (active in Clip & Hybrid modes)
            if (doClip)
            {
                const float rawL = sL;
                const float rawR = sR;
                sL = applyClipAdaa(rawL, ceilVal, smoothedKnee, prevClipIn[0]);
                sR = (ch1 != nullptr) ? applyClipAdaa(rawR, ceilVal, smoothedKnee, prevClipIn[1]) : sL;

                if (params.mode == ModeClip)
                {
                    if (std::abs(rawL) > ceilVal && std::abs(rawL) > 1.0e-6f)
                        blockMinGain = std::min(blockMinGain, std::abs(sL) / std::abs(rawL));
                    if (ch1 != nullptr && std::abs(rawR) > ceilVal && std::abs(rawR) > 1.0e-6f)
                        blockMinGain = std::min(blockMinGain, std::abs(sR) / std::abs(rawR));

                    ch0[i] = std::clamp(sL, -ceilVal, ceilVal);
                    if (ch1 != nullptr)
                        ch1[i] = std::clamp(sR, -ceilVal, ceilVal);
                    continue;
                }
            }
            else
            {
                // Track input history silently so toggling modes never clicks
                prevClipIn[0] = sL;
                prevClipIn[1] = sR;
            }

            // Stage 2: Limiter (Lookahead 2 ms w/ 16-tap 4x ISP  OR  Zero-Lat w/ Hermite 4x ISP)
            if (doLookahead)
            {
                // Push clipped sample into lookahead audio ring & sinc detector history
                audioRing[0][static_cast<size_t>(writePos)] = sL;
                audioRing[1][static_cast<size_t>(writePos)] = sR;

                histRing[0][static_cast<size_t>(histPos)] = sL;
                histRing[1][static_cast<size_t>(histPos)] = sR;

                // Evaluate peak at the center of the 16-tap window (7 samples behind head)
                float pkL = 0.0f;
                float pkR = 0.0f;
                if (doTp)
                {
                    // Align peak evaluation at histPos - 7 so ISP matches the sample in audioRing
                    const int centerIdx = (histPos - kSincCenter + kSincTaps) % kSincTaps;
                    pkL = std::abs(histRing[0][static_cast<size_t>(centerIdx)]);
                    pkR = (ch1 != nullptr) ? std::abs(histRing[1][static_cast<size_t>(centerIdx)]) : pkL;

                    for (int ph = 0; ph < 3; ++ph)
                    {
                        float accL = 0.0f;
                        float accR = 0.0f;
                        const auto& k = sincKernels[static_cast<size_t>(ph)];
                        for (int tap = 0; tap < kSincTaps; ++tap)
                        {
                            const int idx = (histPos - tap + kSincTaps) % kSincTaps;
                            const float h = k[static_cast<size_t>(tap)];
                            accL += histRing[0][static_cast<size_t>(idx)] * h;
                            if (ch1 != nullptr)
                                accR += histRing[1][static_cast<size_t>(idx)] * h;
                        }
                        pkL = std::max(pkL, std::abs(accL));
                        pkR = (ch1 != nullptr) ? std::max(pkR, std::abs(accR)) : pkL;
                    }
                }
                else
                {
                    const int dIdx = (writePos - kSincCenter) & ringMask;
                    pkL = std::abs(audioRing[0][static_cast<size_t>(dIdx)]);
                    pkR = (ch1 != nullptr) ? std::abs(audioRing[1][static_cast<size_t>(dIdx)]) : pkL;
                }

                histPos = (histPos + 1) % kSincTaps;

                // Stereo linking
                const float pkMax = std::max(pkL, pkR);
                const float linkPkL = pkL + link * (pkMax - pkL);
                const float linkPkR = pkR + link * (pkMax - pkR);
                // Combined target gain (use min for single smooth lookahead ring when linked;
                // support partial link cleanly via dual envelopes only in zero-lat; in lookahead,
                // blend peak toward max for identical phase-coherent stereo gain!)
                const float effPk = (link >= 0.999f) ? pkMax : std::max(linkPkL, linkPkR);
                const float targetG = (effPk > ceilVal) ? (ceilVal / effPk) : 1.0f;

                // O(1) monotonic circular deque: sliding min over [n - lookaheadSamples + 1, n]
                while (dequeHead != dequeTail)
                {
                    const int back = (dequeTail - 1) & dequeMask;
                    if (dequeVal[static_cast<size_t>(back)] >= targetG)
                        dequeTail = back;
                    else
                        break;
                }
                dequeIdx[static_cast<size_t>(dequeTail)] = sampleCounter;
                dequeVal[static_cast<size_t>(dequeTail)] = targetG;
                dequeTail = (dequeTail + 1) & dequeMask;

                const int64_t expire = sampleCounter - lookaheadSamples;
                while (dequeHead != dequeTail && dequeIdx[static_cast<size_t>(dequeHead)] <= expire)
                    dequeHead = (dequeHead + 1) & dequeMask;

                const float minG = dequeVal[static_cast<size_t>(dequeHead)];
                ++sampleCounter;

                // Release envelope (exponential user release OR dual-stage program-dependent auto release)
                updateGainEnv(minG, envL, envSlowL, sustainedGrL, doAutoRel);

                // Moving-average attack filter over lookaheadSamples (guarantees gain <= minG at delayed peak!)
                avgSum -= static_cast<double>(avgRing[static_cast<size_t>(avgPos)]);
                avgRing[static_cast<size_t>(avgPos)] = envL;
                avgSum += static_cast<double>(envL);
                avgPos = (avgPos + 1) % lookaheadSamples;
                const float smoothG = static_cast<float>(std::max(0.0, avgSum / static_cast<double>(lookaheadSamples)));
                const float finalG = std::isfinite(smoothG) ? std::min(1.0f, smoothG) : 1.0f;

                // Align delayed audio sample x[n - kSincCenter] exactly with the end of the moving average
                const int totalDelay = lookaheadSamples + kSincCenter - 1;
                const int readAudio = (writePos - totalDelay) & ringMask;
                const float outL = audioRing[0][static_cast<size_t>(readAudio)] * finalG;
                const float outR = (ch1 != nullptr) ? (audioRing[1][static_cast<size_t>(readAudio)] * finalG) : outL;
                writePos = (writePos + 1) & ringMask;

                blockMinGain = std::min(blockMinGain, finalG);
                ch0[i] = std::clamp(outL, -ceilVal, ceilVal);
                if (ch1 != nullptr)
                    ch1[i] = std::clamp(outR, -ceilVal, ceilVal);
            }
            else
            {
                // Zero-latency mode (Wavetable-style soft knee + stereo link + optional causal 4-pt ISP)
                float pkL = std::abs(sL);
                float pkR = (ch1 != nullptr) ? std::abs(sR) : pkL;
                if (doTp)
                {
                    pkL = std::max(pkL, evalHermitePeak(sL, hermiteHist[0]));
                    if (ch1 != nullptr)
                        pkR = std::max(pkR, evalHermitePeak(sR, hermiteHist[1]));
                }
                else
                {
                    hermiteHist[0][2] = hermiteHist[0][1];
                    hermiteHist[0][1] = hermiteHist[0][0];
                    hermiteHist[0][0] = sL;
                    hermiteHist[1][2] = hermiteHist[1][1];
                    hermiteHist[1][1] = hermiteHist[1][0];
                    hermiteHist[1][0] = sR;
                }

                const float pkMax = std::max(pkL, pkR);
                const float effL = pkL + link * (pkMax - pkL);
                const float effR = pkR + link * (pkMax - pkR);

                const float tgL = computeZeroLatTargetGain(effL, ceilVal);
                const float tgR = computeZeroLatTargetGain(effR, ceilVal);

                updateGainEnv(tgL, envL, envSlowL, sustainedGrL, doAutoRel);
                updateGainEnv(tgR, envR, envSlowR, sustainedGrR, doAutoRel);

                blockMinGain = std::min(blockMinGain, std::min(envL, envR));
                ch0[i] = std::clamp(sL * envL, -ceilVal, ceilVal);
                if (ch1 != nullptr)
                    ch1[i] = std::clamp(sR * envR, -ceilVal, ceilVal);
            }
        }

        const float grDb = (blockMinGain < 1.0f && blockMinGain > 1.0e-6f)
            ? (20.0f * std::log10(blockMinGain))
            : 0.0f;
        blockGrDb.store(grDb, std::memory_order_relaxed);
    }

private:
    static constexpr int   kSincTaps   = 16;
    static constexpr int   kSincCenter = 7;
    static constexpr float kHardGuard  = 16.0f; // +24 dBFS safety clamp against corrupt host floats

    static int nextPowerOfTwo(int n) noexcept
    {
        int p = 1;
        while (p < n) p <<= 1;
        return p;
    }

    static float dbToLin(float db) noexcept
    {
        return std::pow(10.0f, db * 0.05f);
    }

    static float sanitize(float x) noexcept
    {
        return std::isfinite(x) ? x : 0.0f;
    }

    void updateUserReleaseCoef(float ms) noexcept
    {
        userRelCoef = std::exp(-1.0f / std::max(1.0f, static_cast<float>(sampleRate * (ms * 0.001))));
    }

    void updateGainEnv(float targetG, float& env, float& envSlow, float& sustained, bool autoRel) noexcept
    {
        if (targetG < env)
        {
            env = targetG;
        }
        else if (autoRel)
        {
            // Dual-stage program-dependent release:
            // Short transients release quickly (~15 ms); sustained heavy GR leans on slow (~180 ms).
            const float grAmt = std::clamp(1.0f - env, 0.0f, 1.0f);
            sustained = relEnvCoef * sustained + (1.0f - relEnvCoef) * grAmt;
            const float slowMix = std::clamp(sustained * 2.5f, 0.0f, 1.0f);
            const float fastNext = fastRelCoef * env + (1.0f - fastRelCoef) * targetG;
            envSlow = (targetG < envSlow) ? targetG : (slowRelCoef * envSlow + (1.0f - slowRelCoef) * targetG);
            env = fastNext * (1.0f - slowMix) + envSlow * slowMix;
        }
        else
        {
            env = userRelCoef * env + (1.0f - userRelCoef) * targetG;
        }

        if (!std::isfinite(env)) env = 1.0f;
        if (!std::isfinite(envSlow)) envSlow = 1.0f;
    }

    static float computeZeroLatTargetGain(float peak, float ceilVal) noexcept
    {
        if (peak > ceilVal)
            return ceilVal / peak;
        const float kneeStart = ceilVal * 0.94f; // -0.54 dB soft knee
        if (peak > kneeStart && ceilVal > kneeStart)
        {
            const float t = (peak - kneeStart) / (ceilVal - kneeStart);
            const float softCeil = peak - 0.03f * (ceilVal - kneeStart) * t * t;
            return std::min(1.0f, softCeil / std::max(1.0e-6f, peak));
        }
        return 1.0f;
    }

    // Exact closed-form odd C1 quadratic soft-knee clipper & its antiderivative.
    // Reduces identically to hard-clip ADAA1 when knee == 0.
    static float softClipEval(float x, float t, float knee) noexcept
    {
        const float ax = std::abs(x);
        const float sgn = (x >= 0.0f) ? 1.0f : -1.0f;
        if (knee <= 1.0e-5f)
            return std::clamp(x, -t, t);

        const float k = 0.5f * knee;
        const float a = t * (1.0f - k);
        const float w = t * k;
        if (ax <= a)
            return x;
        if (ax < a + 2.0f * w)
        {
            const float d = ax - a;
            return sgn * (ax - (d * d) / (4.0f * w));
        }
        return sgn * t;
    }

    static float softClipAntideriv(float x, float t, float knee) noexcept
    {
        const float ax = std::abs(x);
        if (knee <= 1.0e-5f)
            return (ax <= t) ? (0.5f * ax * ax) : (t * ax - 0.5f * t * t);

        const float k = 0.5f * knee;
        const float a = t * (1.0f - k);
        const float w = t * k;
        if (ax <= a)
            return 0.5f * ax * ax;
        const float end = a + 2.0f * w;
        if (ax < end)
        {
            const float d = ax - a;
            return 0.5f * ax * ax - (d * d * d) / (12.0f * w);
        }
        const float fEnd = 0.5f * end * end - (2.0f / 3.0f) * w * w;
        return fEnd + t * (ax - end);
    }

    // Unconditional ADAA1 (no bypass branch inside threshold — avoids switching splatter)
    static float applyClipAdaa(float x, float t, float knee, float& prevX) noexcept
    {
        const float diff = x - prevX;
        float out;
        if (std::abs(diff) < 1.0e-4f)
            out = softClipEval(0.5f * (x + prevX), t, knee);
        else
            out = (softClipAntideriv(x, t, knee) - softClipAntideriv(prevX, t, knee)) / diff;
        prevX = x;
        return out;
    }

    // Causal 4-point Catmull-Rom inter-sample peak estimate for 0 ms latency mode
    static float evalHermitePeak(float x, std::array<float, 3>& h) noexcept
    {
        const float p0 = h[2], p1 = h[1], p2 = h[0], p3 = x;
        h[2] = p1; h[1] = p2; h[0] = p3;

        float pk = std::abs(x);
        for (float t : { 0.25f, 0.5f, 0.75f })
        {
            const float t2 = t * t;
            const float t3 = t2 * t;
            const float v = 0.5f * ((2.0f * p1)
                + (-p0 + p2) * t
                + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
            pk = std::max(pk, std::abs(v));
        }
        return pk;
    }

    void buildSincKernels() noexcept
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double fracs[3] = { 0.25, 0.5, 0.75 };
        for (int ph = 0; ph < 3; ++ph)
        {
            double sum = 0.0;
            for (int tap = 0; tap < kSincTaps; ++tap)
            {
                const double t = static_cast<double>(tap - kSincCenter) - fracs[ph];
                const double win = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(tap + 1) / static_cast<double>(kSincTaps + 1));
                const double val = (std::abs(t) < 1.0e-9) ? 1.0 : (std::sin(kPi * t) / (kPi * t));
                const double wv = val * win;
                sincKernels[static_cast<size_t>(ph)][static_cast<size_t>(tap)] = static_cast<float>(wv);
                sum += wv;
            }
            if (std::abs(sum) > 1.0e-9)
            {
                const float invSum = static_cast<float>(1.0 / sum);
                for (int tap = 0; tap < kSincTaps; ++tap)
                    sincKernels[static_cast<size_t>(ph)][static_cast<size_t>(tap)] *= invSum;
            }
        }
    }

    double sampleRate = 48000.0;
    Params params;

    int lookaheadSamples = 96;
    int ringMask = 0;
    int writePos = 0;
    int histPos = 0;
    std::array<std::vector<float>, 2> audioRing;
    std::array<std::vector<float>, 2> histRing;
    std::array<std::array<float, 3>, 2> hermiteHist{};
    std::array<std::array<float, kSincTaps>, 3> sincKernels{};

    int dequeCap = 0;
    int dequeMask = 0;
    int dequeHead = 0;
    int dequeTail = 0;
    int64_t sampleCounter = 0;
    std::vector<int64_t> dequeIdx;
    std::vector<float>   dequeVal;

    std::vector<float> avgRing;
    int avgPos = 0;
    double avgSum = 0.0;

    float paramSmoothCoef = 0.004f;
    float userRelCoef     = 0.9996f;
    float fastRelCoef     = 0.9986f;
    float slowRelCoef     = 0.99988f;
    float relEnvCoef      = 0.99958f;

    float smoothedDriveLin = 1.0f;
    float smoothedCeilLin  = 0.98855f;
    float smoothedKnee     = 0.3f;

    std::array<float, 2> prevClipIn{};
    float envL = 1.0f, envR = 1.0f;
    float envSlowL = 1.0f, envSlowR = 1.0f;
    float sustainedGrL = 0.0f, sustainedGrR = 0.0f;

    std::atomic<float> blockGrDb { 0.0f };
};
