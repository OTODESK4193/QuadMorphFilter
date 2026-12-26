// ==========================================
// TptFilter/Ladder/TptFilter_Ladder.cpp
// Model 1 (Moog Ladder V2: 4-stage tanh + asymmetry + bass comp + continuous NR)
// Model 2 (TB-303 V2: coupled 18nF/33nF ZDF diode ladder + 160 Hz FB HPF)
// Model 12 (CEM3320), Model 13 (SSM2040), Model 15 (Jupiter)
// ==========================================
#include "TptFilter_Ladder.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace TptFilter_Ladder
{
    // Deterministic xorshift32 thermal noise seed in [-1, +1]
    static inline float nextThermalNoise(uint32_t& rng) noexcept
    {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (static_cast<float>(rng & 0x00FFFFFFu) * (1.0f / 8388608.0f)) - 1.0f;
    }

    // Zero-centered asymmetric tanh saturation: f(0) = 0, subtle even-order harmonics when driven
    static inline float asymTanh(float x, float bias, float tanhBias, float& outSech2) noexcept
    {
        const float t = std::tanh(x + bias);
        outSech2 = 1.0f - t * t;
        return t - tanhBias;
    }

    static inline float asymTanhEval(float x, float bias, float tanhBias) noexcept
    {
        return std::tanh(x + bias) - tanhBias;
    }

    static inline float tpt1HPF(float x, float& s, float g) noexcept
    {
        const float v = (x - s) * g / (1.0f + g);
        const float lp = v + s;
        s = lp + v;
        return x - lp;
    }

    // =========================================================================
    // Model 2 (TB-303): Precompute coupled 18nF/33nF tridiagonal Thomas factors
    //   tau1*s*y1 = (u - y1) + (y2 - y1)    (tau1 = 18/33)
    //   tau2*s*y2 = (y1 - y2) + (y3 - y2)   (tau2 = 1)
    //   tau3*s*y3 = (y2 - y3) + (y4 - y3)   (tau3 = 1)
    //   tau4*s*y4 = (y3 - y4)               (tau4 = 1)
    // Linearized pole peak sits at w_osc = 1.421 -> scale pole cutoff by 1/1.421.
    // =========================================================================
    void updateCoeffs(TptFilterState& st)
    {
        if (st.filterModel != 2) return;
        const float fs = static_cast<float>(st.sampleRate);

        static constexpr float accentPhi[4] = { 1.0f, 1.21f, 1.56f, 1.56f };
        const float phi = accentPhi[juce::jlimit(0, 3, st.slopeIdx)];

        constexpr float kDiodeWosc = 1.421f;
        const float safeFc = std::clamp((st.smoothedDigitalCutoff * phi) / kDiodeWosc,
                                        20.0f, fs * 0.45f);
        const float gBase = std::tan(juce::MathConstants<float>::pi * safeFc / fs);
        const float g1 = gBase * (33.0f / 18.0f); // 18 nF vs 33 nF bottom capacitor asymmetry

        st.diode_g1   = g1;
        st.diode_g    = gBase;
        st.diode_ghpf = std::tan(juce::MathConstants<float>::pi * 160.0f / fs); // C20/R47 FB HPF
        st.diode_h    = std::tan(juce::MathConstants<float>::pi * 8.0f   / fs); // Output DC blocker

        // Tridiagonal matrix:
        //   d = [1+2*g1, 1+2*gBase, 1+2*gBase, 1+gBase]
        //   c = [-g1, -gBase, -gBase]
        //   a = [-gBase, -gBase, -gBase]
        const float d[4] = { 1.0f + 2.0f * g1, 1.0f + 2.0f * gBase, 1.0f + 2.0f * gBase, 1.0f + gBase };
        const float c[3] = { -g1, -gBase, -gBase };
        const float a[3] = { -gBase, -gBase, -gBase };

        st.diodeDp[0] = d[0];
        for (int i = 1; i < 4; ++i)
        {
            st.diodeM[i - 1] = a[i - 1] / st.diodeDp[i - 1];
            st.diodeDp[i] = d[i] - st.diodeM[i - 1] * c[i - 1];
        }

        // Precompute unit-input open-loop response y_u for rhs = [g1, 0, 0, 0]
        float rp[4] = { g1, 0.0f, 0.0f, 0.0f };
        for (int i = 1; i < 4; ++i)
            rp[i] -= st.diodeM[i - 1] * rp[i - 1];

        st.diodeYu[3] = rp[3] / st.diodeDp[3];
        for (int i = 2; i >= 0; --i)
            st.diodeYu[i] = (rp[i] - c[i] * st.diodeYu[i + 1]) / st.diodeDp[i];
    }

    // =========================================================================
    // Model 2: TB-303 Coupled Diode Ladder (18nF/33nF + 160 Hz FB HPF + Accent)
    // =========================================================================
    static float processDiodeLadder(int ch, float x, TptFilterState& st) noexcept
    {
        float& s1 = st.zdfState[0][ch][0];
        float& s2 = st.zdfState[0][ch][1];
        float& s3 = st.zdfState[0][ch][2];
        float& s4 = st.zdfState[0][ch][3];

        // Exact k_osc for 18nF/33nF coupled ladder is ~21.56
        const int accIdx = juce::jlimit(0, 2, st.slopeIdx);
        const float kMax = (accIdx == 0) ? 18.5f : (accIdx == 1) ? 21.0f : 23.5f;
        const float accDrive = (accIdx == 0) ? 1.15f : (accIdx == 1) ? 1.55f : 2.10f;
        const float k = juce::jlimit(0.0f, kMax, juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.0f, kMax));

        // Deterministic tiny thermal noise seed near self-oscillation (no DC offset)
        const float noise = (k > 15.0f) ? (nextThermalNoise(st.noiseRng[ch]) * 2.0e-6f) : 0.0f;
        const float xIn = x * accDrive + noise;

        // Zero-input response y_s via precomputed Thomas factors
        const float c[3] = { -st.diode_g1, -st.diode_g, -st.diode_g };
        float rp[4] = { s1, s2, s3, s4 };
        for (int i = 1; i < 4; ++i)
            rp[i] -= st.diodeM[i - 1] * rp[i - 1];

        float ys[4];
        ys[3] = rp[3] / st.diodeDp[3];
        for (int i = 2; i >= 0; --i)
            ys[i] = (rp[i] - c[i] * ys[i + 1]) / st.diodeDp[i];

        // 160 Hz feedback-path HPF (C20/R47): y4_hp = (y4 - fbHpfS) / (1 + ghpf)
        const float invHp = 1.0f / (1.0f + st.diode_ghpf);
        const float A = k * st.diodeYu[3] * invHp;
        const float B = xIn - k * (ys[3] - st.diodeFbHpfS[ch]) * invHp;

        // Subtle asymmetric diode saturation (zero-centered: f(0) = 0)
        constexpr float kBias = 0.03f;
        const float kTanhBias = 0.0299910032f; // std::tanh(0.03f)

        // Globally convergent NR for v + A * (tanh(v + b) - tanh(b)) = B (f'(v) >= 1.0 always!)
        float v = B / (1.0f + A);
        for (int nr = 0; nr < 6; ++nr)
        {
            float sech2 = 1.0f;
            const float fVal = v + A * asymTanh(v, kBias, kTanhBias, sech2) - B;
            const float fPrime = 1.0f + A * sech2;
            const float dv = std::clamp(fVal / fPrime, -2.0f, 2.0f);
            v -= dv;
            if (std::abs(dv) < 1.0e-6f) break;
        }
        const float uNl = asymTanhEval(v, kBias, kTanhBias);

        // Coupled stage outputs & TPT integrator state updates
        float y[4];
        for (int i = 0; i < 4; ++i)
        {
            y[i] = ys[i] + st.diodeYu[i] * uNl;
            st.zdfState[0][ch][i] = 2.0f * y[i] - st.zdfState[0][ch][i];
        }

        // Update 160 Hz feedback-path HPF state (feedback only — output keeps full bass!)
        const float vh = (y[3] - st.diodeFbHpfS[ch]) * st.diode_ghpf * invHp;
        const float lph = vh + st.diodeFbHpfS[ch];
        st.diodeFbHpfS[ch] = lph + vh;

        // Gentle output saturation + 8 Hz DC blocker + smooth gain scaling across k
        const float ySat = std::tanh(y[3] * (1.0f + k * 0.06f));
        return tpt1HPF(ySat, st.diodeHpfS[ch], st.diode_h) * 0.9f;
    }

    // =========================================================================
    // Model 1 (Moog Ladder V2): Full 4-stage tanh + asymmetry + bass comp + NR
    // =========================================================================
    static float processMoogStage(int stage, int ch, float x, TptFilterState& st) noexcept
    {
        float& s1 = st.zdfState[stage][ch][0];
        float& s2 = st.zdfState[stage][ch][1];
        float& s3 = st.zdfState[stage][ch][2];
        float& s4 = st.zdfState[stage][ch][3];

        // Subtle analog component mismatch per pole (keeps stereo imaging tight)
        static constexpr float kMismatch[4] = { 0.994f, 1.005f, 0.997f, 1.003f };
        // Subtle per-stage bias for warm even-order harmonics (zero-centered at rest)
        static constexpr float kBias[4]     = { 0.014f, -0.010f, 0.012f, -0.009f };
        static constexpr float kTanhBias[4] = { 0.013999085f, -0.009999667f, 0.011999424f, -0.008999757f };

        const float gBase = st.g;
        const float g0 = gBase * kMismatch[0], G0 = g0 / (1.0f + g0), inv0 = 1.0f / (1.0f + g0);
        const float g1 = gBase * kMismatch[1], G1 = g1 / (1.0f + g1), inv1 = 1.0f / (1.0f + g1);
        const float g2 = gBase * kMismatch[2], G2 = g2 / (1.0f + g2), inv2 = 1.0f / (1.0f + g2);
        const float g3 = gBase * kMismatch[3], G3 = g3 / (1.0f + g3), inv3 = 1.0f / (1.0f + g3);

        const float S1 = s1 * inv0;
        const float S2 = s2 * inv1;
        const float S3 = s3 * inv2;
        const float S4 = s4 * inv3;

        const bool twoPole = (st.slopeIdx == 0);
        const float k = twoPole ? (st.ladderRes * 0.45f) : st.ladderRes; // 2-pole musical peak vs 4-pole self-osc

        // Classic bass compensation (0.45 preserves analog weight without losing Moog punch)
        constexpr float kBassComp = 0.45f;
        const float noise = (k > 3.5f) ? (nextThermalNoise(st.noiseRng[ch]) * 2.0e-6f) : 0.0f;
        const float xComp = x * (1.0f + k * kBassComp) + noise;

        // Continuous Newton-Raphson across full resonance range (NO hybrid step at k = 4.0)
        float u = xComp - k * (twoPole ? (G1 * S1 + S2) : (G1 * G2 * G3 * S1 + G2 * G3 * S2 + G3 * S3 + S4));
        const float Gprod = twoPole ? (G0 * G1) : (G0 * G1 * G2 * G3);
        u /= (1.0f + k * Gprod);

        float t0 = 0.0f, t1 = 0.0f, t2 = 0.0f, t3 = 0.0f;
        for (int nr = 0; nr < 6; ++nr)
        {
            float d0 = 1.0f, d1 = 1.0f, d2 = 1.0f, d3 = 1.0f;
            t0 = asymTanh(u,             kBias[0], kTanhBias[0], d0);
            const float lp1 = G0 * t0 + S1;
            t1 = asymTanh(lp1,           kBias[1], kTanhBias[1], d1);
            const float lp2 = G1 * t1 + S2;
            t2 = asymTanh(lp2,           kBias[2], kTanhBias[2], d2);

            float fVal, dChain;
            if (twoPole)
            {
                fVal = u + k * t2 - xComp;
                dChain = G0 * G1 * d0 * d1 * d2;
            }
            else
            {
                const float lp3 = G2 * t2 + S3;
                t3 = asymTanh(lp3,       kBias[3], kTanhBias[3], d3);
                const float lp4 = G3 * t3 + S4;
                const float y4 = std::tanh(lp4);
                const float d4 = 1.0f - y4 * y4;
                fVal = u + k * y4 - xComp;
                dChain = G0 * G1 * G2 * G3 * d0 * d1 * d2 * d3 * d4;
            }

            const float fPrime = 1.0f + k * dChain;
            const float du = std::clamp(fVal / std::max(1.0e-6f, fPrime), -1.0f, 1.0f);
            u -= du;
            if (std::abs(du) < 1.0e-6f) break;
        }

        // Update 4 nonlinear ZDF states with converged u
        const float uSat = asymTanhEval(u, kBias[0], kTanhBias[0]);
        const float v1 = (uSat - s1) * G0;
        const float y1 = asymTanhEval(v1 + s1, kBias[1], kTanhBias[1]);
        s1 += 2.0f * v1;

        const float v2 = (y1 - s2) * G1;
        const float y2 = asymTanhEval(v2 + s2, kBias[2], kTanhBias[2]);
        s2 += 2.0f * v2;

        const float v3 = (y2 - s3) * G2;
        const float y3 = asymTanhEval(v3 + s3, kBias[3], kTanhBias[3]);
        s3 += 2.0f * v3;

        const float v4 = (y3 - s4) * G3;
        const float y4 = std::tanh(v4 + s4);
        s4 += 2.0f * v4;

        if (twoPole)
        {
            if (st.filterType == 0)      return y2;
            else if (st.filterType == 1) return 2.0f * (y1 - y2);
            else if (st.filterType == 2) return uSat - 2.0f * y1 + y2;
            else                         return y2 + (uSat - 2.0f * y1 + y2);
        }
        else
        {
            if (st.filterType == 0)      return y4;
            else if (st.filterType == 1) return 4.0f * (y2 - y4);
            else if (st.filterType == 2) return uSat - 4.0f * y1 + 6.0f * y2 - 4.0f * y3 + y4;
            else                         return y4 + (uSat - 4.0f * y1 + 6.0f * y2 - 4.0f * y3 + y4);
        }
    }

    // =========================================================================
    // Model 12 (CEM3320) & Model 13 (SSM2040): True 4-stage nonlinear ZDF-NR
    //   Model 12: zero-bias symmetric OTA tanh, bassComp=0.20 (tight OB-Xa / P5 Rev3)
    //   Model 13: alternating +/-0.055 bias, bassComp=0.30 (greasy P5 Rev1/2)
    // =========================================================================
    static float processOtaLadderStage(int stage, int ch, float x, TptFilterState& st,
                                       const float (&kBias)[4], const float (&kTanhBias)[4],
                                       float kBassComp) noexcept
    {
        float& s1 = st.zdfState[stage][ch][0];
        float& s2 = st.zdfState[stage][ch][1];
        float& s3 = st.zdfState[stage][ch][2];
        float& s4 = st.zdfState[stage][ch][3];

        const float g = st.g;
        const float G = st.ladderG;
        const float inv = 1.0f / (1.0f + g);

        const float S1 = s1 * inv;
        const float S2 = s2 * inv;
        const float S3 = s3 * inv;
        const float S4 = s4 * inv;

        const bool twoPole = (st.slopeIdx == 0);
        const float k = twoPole ? (st.ladderRes * 0.45f) : st.ladderRes;

        const float noise = (k > 3.5f) ? (nextThermalNoise(st.noiseRng[ch]) * 2.0e-6f) : 0.0f;
        const float xComp = x * (1.0f + k * kBassComp) + noise;

        const float sigma = twoPole
            ? (G * S1 + S2)
            : (G * G * G * S1 + G * G * S2 + G * S3 + S4);
        const float Gprod = twoPole ? (G * G) : (G * G * G * G);
        float u = (xComp - k * sigma) / (1.0f + k * Gprod);

        for (int nr = 0; nr < 6; ++nr)
        {
            float d0 = 1.0f, d1 = 1.0f, d2 = 1.0f, d3 = 1.0f;
            const float t0 = asymTanh(u, kBias[0], kTanhBias[0], d0);
            const float t1 = asymTanh(G * t0 + S1, kBias[1], kTanhBias[1], d1);
            const float t2 = asymTanh(G * t1 + S2, kBias[2], kTanhBias[2], d2);

            float fVal, dChain;
            if (twoPole)
            {
                fVal = u + k * t2 - xComp;
                dChain = G * G * d0 * d1 * d2;
            }
            else
            {
                const float t3 = asymTanh(G * t2 + S3, kBias[3], kTanhBias[3], d3);
                const float lp4 = G * t3 + S4;
                const float y4 = std::tanh(lp4);
                const float d4 = 1.0f - y4 * y4;
                fVal = u + k * y4 - xComp;
                dChain = G * G * G * G * d0 * d1 * d2 * d3 * d4;
            }

            const float fPrime = 1.0f + k * dChain;
            const float du = std::clamp(fVal / std::max(1.0e-6f, fPrime), -1.0f, 1.0f);
            u -= du;
            if (std::abs(du) < 1.0e-6f) break;
        }

        const float uSat = asymTanhEval(u, kBias[0], kTanhBias[0]);
        const float v1 = (uSat - s1) * G;
        const float y1 = asymTanhEval(v1 + s1, kBias[1], kTanhBias[1]);
        s1 += 2.0f * v1;

        const float v2 = (y1 - s2) * G;
        const float y2 = asymTanhEval(v2 + s2, kBias[2], kTanhBias[2]);
        s2 += 2.0f * v2;

        const float v3 = (y2 - s3) * G;
        const float y3 = asymTanhEval(v3 + s3, kBias[3], kTanhBias[3]);
        s3 += 2.0f * v3;

        const float v4 = (y3 - s4) * G;
        const float y4 = std::tanh(v4 + s4);
        s4 += 2.0f * v4;

        if (twoPole)
        {
            if (st.filterType == 0)      return y2;
            else if (st.filterType == 1) return 2.0f * (y1 - y2);
            else if (st.filterType == 2) return uSat - 2.0f * y1 + y2;
            else                         return y2 + (uSat - 2.0f * y1 + y2);
        }
        else
        {
            if (st.filterType == 0)      return y4;
            else if (st.filterType == 1) return 4.0f * (y2 - y4);
            else if (st.filterType == 2) return uSat - 4.0f * y1 + 6.0f * y2 - 4.0f * y3 + y4;
            else                         return y4 + (uSat - 4.0f * y1 + 6.0f * y2 - 4.0f * y3 + y4);
        }
    }

    float processSample(int channel, float x, TptFilterState& st)
    {
        float out = x;
        const int m = st.filterModel;
        const int ch = channel;

        if (m == 2)
        {
            for (int stage = 0; stage < st.currentStages; ++stage)
                out = processDiodeLadder(ch, out, st);
            return out;
        }

        if (m == 1)
        {
            for (int stage = 0; stage < st.currentStages; ++stage)
                out = processMoogStage(stage, ch, out, st);
            return out;
        }

        if (m == 12)
        {
            static constexpr float kZeroBias[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for (int stage = 0; stage < st.currentStages; ++stage)
                out = processOtaLadderStage(stage, ch, out, st, kZeroBias, kZeroBias, 0.20f);
            return out;
        }

        if (m == 13)
        {
            static constexpr float kSsmBias[4] = { 0.055f, -0.055f, 0.055f, -0.055f };
            static const float kSsmTanhBias[4] = {
                std::tanh(0.055f), std::tanh(-0.055f), std::tanh(0.055f), std::tanh(-0.055f)
            };
            for (int stage = 0; stage < st.currentStages; ++stage)
                out = processOtaLadderStage(stage, ch, out, st, kSsmBias, kSsmTanhBias, 0.30f);
            return out;
        }

        if (m == 15)
        {
            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                float s1_ = st.zdfState[stage][ch][0];
                float s2_ = st.zdfState[stage][ch][1];
                float s3_ = st.zdfState[stage][ch][2];
                float s4_ = st.zdfState[stage][ch][3];
                const float inv1pg = 1.0f / (1.0f + st.g);
                float S1 = s1_ * inv1pg;
                float S2 = s2_ * inv1pg;
                float S3 = s3_ * inv1pg;
                float S4 = s4_ * inv1pg;
                const float G  = st.ladderG;
                const float G2 = G * G;
                const float G3 = G * G2;
                float sigma = G3 * S1 + G2 * S2 + G * S3 + S4;
                float c = out - st.ladderRes * sigma;

                float u_pre = c;
                if (st.ladderRes > 3.5f) u_pre += 1e-6f;
                float u = u_pre / (1.0f + std::abs(u_pre * 0.5f));

                float v1 = (u - s1_) * st.ladderG;
                float y1 = std::tanh(v1 + s1_);
                st.zdfState[stage][ch][0] = s1_ + 2.0f * v1;

                float v2 = (y1 - s2_) * st.ladderG;
                float y2 = std::tanh(v2 + s2_);
                st.zdfState[stage][ch][1] = s2_ + 2.0f * v2;

                float v3 = (y2 - s3_) * st.ladderG;
                float y3 = std::tanh(v3 + s3_);
                st.zdfState[stage][ch][2] = s3_ + 2.0f * v3;

                float v4 = (y3 - s4_) * st.ladderG;
                float y4 = std::tanh(v4 + s4_);
                st.zdfState[stage][ch][3] = s4_ + 2.0f * v4;

                if (st.slopeIdx == 0) {
                    if (st.filterType == 0)      out = y2;
                    else if (st.filterType == 1) out = 2.0f * (y1 - y2);
                    else if (st.filterType == 2) out = out - 2.0f * y1 + y2;
                    else                         out = y2 + (out - 2.0f * y1 + y2);
                }
                else {
                    if (st.filterType == 0)      out = y4;
                    else if (st.filterType == 1) out = 4.0f * (y2 - y4);
                    else if (st.filterType == 2) out = out - 4.0f * y1 + 6.0f * y2 - 4.0f * y3 + y4;
                    else                         out = y4 + (out - 4.0f * y1 + 6.0f * y2 - 4.0f * y3 + y4);
                }
            }
        }
        return out;
    }
} // namespace TptFilter_Ladder
