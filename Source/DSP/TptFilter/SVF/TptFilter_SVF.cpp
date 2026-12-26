// ==========================================
// TptFilter/SVF/TptFilter_SVF.cpp
// Model 0,3,4,6,7,9,14,16,23
// ==========================================
#include "TptFilter_SVF.h"
#include <cmath>
#include <algorithm>

namespace TptFilter_SVF
{

    float processSample(int channel, float x, TptFilterState& st)
    {
        float out = x;
        const int m = st.filterModel;
        const int ch = channel;

        // ----- Model 0: Clean SVF (Vicanek-TPT matched LP + unity-peak BP) -----
        if (m == 0)
        {
            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float hp = (out - (2.0f * st.R + st.g) * st.s1[stage][ch]
                    - st.s2[stage][ch]) * st.h;
                const float bp = st.g * hp + st.s1[stage][ch];
                const float lp = st.g * bp + st.s2[stage][ch];
                st.s1[stage][ch] = st.g * hp + bp;
                st.s2[stage][ch] = st.g * bp + lp;
                if (st.filterType == 0)      out = lp - st.svfNyqMatch * hp; // Matched LP (DC=1, Nyquist=analog)
                else if (st.filterType == 1) out = 2.0f * st.R * bp;          // Unity-peak BP (0 dB at fc)
                else if (st.filterType == 2) out = hp;
                else                         out = lp + hp;
            }
        }
        // ----- Model 4: Bitcrush (V1.5.3: Type-linked analog reconstruction SVF) -----
        else if (m == 4)
        {
            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float hp = (out - (2.0f * st.R + st.g) * st.s1[stage][ch]
                    - st.s2[stage][ch]) * st.h;
                const float bp = st.g * hp + st.s1[stage][ch];
                const float lp = st.g * bp + st.s2[stage][ch];
                st.s1[stage][ch] = st.g * hp + bp;
                st.s2[stage][ch] = st.g * bp + lp;
                if (st.filterType == 0)      out = std::tanh(lp * 1.15f) * (1.0f / 1.15f); // Warm
                else if (st.filterType == 1) out = 2.0f * st.R * bp;                       // Focus (unity BP)
                else if (st.filterType == 2) out = std::tanh(hp * 1.10f) * (1.0f / 1.10f); // Bright
                else                         out = lp + hp;                                // Hollow (Notch)
            }
        }
        // ----- Model 3: SEM (Oberheim) V1.5.3 - instantaneous ZDF-NR CA3080 OTA -----
        //   Light input OTA sat + instantaneous implicit NR on bp + A*tanh(bp) = B
        //   where A = 2R*g/(1+g^2), B = (g*inSat + s1 - g*s2)/(1+g^2).
        //   Globally convergent (f'(bp) = 1 + A*sech^2(bp) >= 1.0).
        //   Type 0 (LP) uses Vicanek-TPT matched LP (lp - svfNyqMatch*hp).
        else if (m == 3)
        {
            const float inv1g2 = 1.0f / (1.0f + st.g * st.g);
            const float A = 2.0f * st.R * st.g * inv1g2;
            constexpr float kInDrive = 1.10f;
            constexpr float kInvInDrive = 1.0f / kInDrive;
            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float inSat = std::tanh(out * kInDrive) * kInvInDrive;
                float& s1 = st.s1[stage][ch];
                float& s2 = st.s2[stage][ch];
                const float B = (st.g * inSat + s1 - st.g * s2) * inv1g2;

                float bp = B / (1.0f + A);
                float bpSat = 0.0f;
                for (int nr = 0; nr < 6; ++nr)
                {
                    bpSat = std::tanh(bp);
                    const float sech2 = 1.0f - bpSat * bpSat;
                    const float fVal = bp + A * bpSat - B;
                    const float fPrime = 1.0f + A * sech2;
                    const float dbp = fVal / fPrime;
                    bp -= dbp;
                    if (std::abs(dbp) < 1.0e-6f)
                    {
                        bpSat = std::tanh(bp);
                        break;
                    }
                }

                const float hp = (inSat - 2.0f * st.R * bpSat - st.g * s1 - s2) * inv1g2;
                const float lp = st.g * bp + s2;
                s1 = st.g * hp + bp;
                s2 = st.g * bp + lp;
                if (st.filterType == 0)      out = lp - st.svfNyqMatch * hp; // Vicanek matched LP
                else if (st.filterType == 1) out = bp;
                else if (st.filterType == 2) out = hp;
                else                         out = lp + hp;
            }
        }
        // ----- Model 14: CS-80 IG00156 (V1.5.6: damping-controlled ZDF-NR SVF) -----
        // Mild input transconductance sat + asymmetric BP feedback clipping solved via 1D NR.
        // Q is capped around 8.5 (in TptFilter.cpp) so high Res "barks" smoothly without runaway.
        else if (m == 14)
        {
            const float inv1g2 = 1.0f / (1.0f + st.g * st.g);
            const float A = 2.0f * st.R * st.g * inv1g2;
            constexpr float kInDrive = 1.15f;
            constexpr float kInvInDrive = 1.0f / kInDrive;
            constexpr float kBias = 0.05f;
            constexpr float kTanhBias = 0.04995837f; // std::tanh(0.05f)

            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float inSat = std::tanh(out * kInDrive) * kInvInDrive;
                float& s1 = st.s1[stage][ch];
                float& s2 = st.s2[stage][ch];
                const float B = (st.g * inSat + s1 - st.g * s2) * inv1g2;

                float bp = B / (1.0f + A);
                float bpSat = 0.0f;
                for (int nr = 0; nr < 6; ++nr)
                {
                    const float t = std::tanh(bp + kBias);
                    bpSat = t - kTanhBias;
                    const float sech2 = 1.0f - t * t;
                    const float fVal = bp + A * bpSat - B;
                    const float fPrime = 1.0f + A * sech2;
                    const float dbp = fVal / fPrime;
                    bp -= dbp;
                    if (std::abs(dbp) < 1.0e-6f)
                    {
                        bpSat = std::tanh(bp + kBias) - kTanhBias;
                        break;
                    }
                }

                const float hp = (inSat - 2.0f * st.R * bpSat - st.g * s1 - s2) * inv1g2;
                const float lp = st.g * bp + s2;
                s1 = st.g * hp + bp;
                s2 = st.g * bp + lp;
                if (st.filterType == 0)      out = lp - st.svfNyqMatch * hp;
                else if (st.filterType == 2) out = hp;
                else                         out = lp + hp;
            }
        }
        // ----- Model 6: Comb Filter (V1.5.4: cubic Lagrange FIR + per-type damping) -----
        // Stateless 3rd-order Lagrange interpolation eliminates IIR allpass modulation clicks
        // and preserves exact delay D = SR / fc up to high frequencies.
        //   Type 0 (Warm):  +FB with 4.5 kHz 1-pole LP damping + soft tanh
        //   Type 1 (Metal): -FB with shallow 14 kHz damping + subtle asymmetric saturation
        //   Type 2 (Comb):  clean FF +fb
        //   Type 3 (Phase): clean FF -fb
        else if (m == 6)
        {
            const float sr = static_cast<float>(st.sampleRate);
            const float maxDelay = static_cast<float>(TptFilterState::kCombBufMask - 3);
            const float targetDelay = juce::jlimit(2.0f, maxDelay,
                sr / juce::jlimit(20.0f, 20000.0f, st.smoothedDigitalCutoff));
            if (st.combDelaySmoothed[ch] <= 0.0f)
                st.combDelaySmoothed[ch] = targetDelay;
            else
                st.combDelaySmoothed[ch] += st.combDelayCoef * (targetDelay - st.combDelaySmoothed[ch]);

            const float delaySamples = juce::jlimit(2.0f, maxDelay, st.combDelaySmoothed[ch]);
            const int   dInt = juce::jlimit(2, TptFilterState::kCombBufMask - 3,
                static_cast<int>(std::floor(delaySamples)));
            const float mu = delaySamples - static_cast<float>(dInt);

            // 3rd-order Lagrange weights centered at t = 0 -> exact delay dInt + mu
            const float c_m1 = -mu * (mu - 1.0f) * (mu - 2.0f) * (1.0f / 6.0f);
            const float c_0  =  (mu + 1.0f) * (mu - 1.0f) * (mu - 2.0f) * 0.5f;
            const float c_1  = -(mu + 1.0f) * mu * (mu - 2.0f) * 0.5f;
            const float c_2  =  (mu + 1.0f) * mu * (mu - 1.0f) * (1.0f / 6.0f);

            float fb = juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.0f, 0.95f);
            if (st.filterType == 1 || st.filterType == 3) fb = -fb;

            constexpr float kMetalBias = 0.04f;
            constexpr float kMetalTanhBias = 0.03997868f; // std::tanh(0.04f)
            const float dampAlpha = (st.filterType == 0) ? st.combDampWarmAlpha : st.combDampMetalAlpha;
            const float dampOneMinus = 1.0f - dampAlpha;

            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const int w = st.combWriteIdx[stage][ch];
                const auto& buf = st.combBuffer[stage][ch];
                const int r_m1 = (w - (dInt - 1)) & TptFilterState::kCombBufMask;
                const int r_0  = (w - dInt)       & TptFilterState::kCombBufMask;
                const int r_1  = (w - (dInt + 1)) & TptFilterState::kCombBufMask;
                const int r_2  = (w - (dInt + 2)) & TptFilterState::kCombBufMask;

                const float delayed = c_m1 * buf[r_m1] + c_0 * buf[r_0] + c_1 * buf[r_1] + c_2 * buf[r_2];

                float combOut = 0.0f;
                if (st.filterType == 0 || st.filterType == 1)
                {
                    st.combDampState[stage][ch] += dampOneMinus * (delayed - st.combDampState[stage][ch]);
                    const float fbSig = (st.filterType == 0)
                        ? st.combDampState[stage][ch]
                        : (0.75f * delayed + 0.25f * st.combDampState[stage][ch]);
                    const float sum = out + fbSig * fb;
                    const float toBuffer = (st.filterType == 0)
                        ? std::tanh(sum)
                        : (std::tanh(sum + kMetalBias) - kMetalTanhBias);
                    st.combBuffer[stage][ch][w] = toBuffer;
                    combOut = toBuffer;
                }
                else
                {
                    st.combBuffer[stage][ch][w] = out;
                    combOut = out + delayed * fb;
                }
                st.combWriteIdx[stage][ch] = (w + 1) & TptFilterState::kCombBufMask;
                out = combOut;
            }
        }
        // ----- Model 7: MS-20 Korg35 Sallen-Key (V1.5.4: true ZDF-TPT + diode NR) -----
        // Zavalishin / Pirkle AN-5 topology:
        //   Two 1-pole TPT LP stages with BP positive feedback v = y1 - y2 and
        //   zero-centered asymmetric silicon-diode clipping solved via 1D NR.
        //   Linear prototype: H(s) = {1, s, s^2, 1+s^2} / (s^2 + (2 - k)*s + 1).
        //   Self-oscillates cleanly at k = 2.0; worst-case F'(v) >= 0.2875 at k = 2.85.
        else if (m == 7)
        {
            const float G = st.g / (1.0f + st.g);
            const float inv1pg = 1.0f / (1.0f + st.g);
            const float kMax = (st.currentStages > 1) ? 2.40f : 2.85f;
            const float ms_k = juce::jmap(juce::jlimit(0.1f, 10.0f, st.currentResVal), 0.1f, 10.0f, 0.0f, kMax);
            const float A = ms_k * G * (1.0f - G);
            const float dcAlpha = st.ms20DcAlpha;

            constexpr float kDiodeBias = 0.08f;
            constexpr float kDiodeTanhBias = 0.07982977f; // std::tanh(0.08f)

            // Deterministic thermal noise seed near self-oscillation (no DC offset)
            float noise = 0.0f;
            if (ms_k > 1.95f)
            {
                uint32_t& rng = st.noiseRng[ch];
                rng ^= rng << 13;
                rng ^= rng >> 17;
                rng ^= rng << 5;
                noise = ((static_cast<float>(rng & 0x00FFFFFFu) * (1.0f / 8388608.0f)) - 1.0f) * 2.0e-6f;
            }

            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float xIn = (stage == 0) ? (out + noise) : out;
                const float S1 = st.sk_s1[stage][ch] * inv1pg;
                const float S2 = st.sk_s2[stage][ch] * inv1pg;

                const float B = G * (1.0f - G) * xIn + (1.0f - G) * S1 - S2;
                float v = B / std::max(0.05f, 1.0f - A);
                float dVal = 0.0f;
                for (int nr = 0; nr < 6; ++nr)
                {
                    const float t = std::tanh(v + kDiodeBias);
                    dVal = t - kDiodeTanhBias;
                    const float sech2 = 1.0f - t * t;
                    const float fVal = v - A * dVal - B;
                    const float fPrime = 1.0f - A * sech2;
                    const float dv = std::clamp(fVal / std::max(0.05f, fPrime), -2.0f, 2.0f);
                    v -= dv;
                    if (std::abs(dv) < 1.0e-6f)
                    {
                        dVal = std::tanh(v + kDiodeBias) - kDiodeTanhBias;
                        break;
                    }
                }

                const float u = xIn + ms_k * dVal;
                const float y1 = G * u + S1;
                const float y2 = G * y1 + S2;
                st.sk_s1[stage][ch] = 2.0f * y1 - st.sk_s1[stage][ch];
                st.sk_s2[stage][ch] = 2.0f * y2 - st.sk_s2[stage][ch];

                const float lp = y2;
                const float bp = y1 - y2;
                const float hp = u - 2.0f * y1 + y2;
                float rawOut;
                if (st.filterType == 0)      rawOut = lp;
                else if (st.filterType == 1) rawOut = bp;
                else if (st.filterType == 2) rawOut = hp;
                else                         rawOut = lp + hp;

                // 3.5 Hz DC blocker keeps asymmetric diode bias centered across all types
                const float blocked = rawOut - st.ms20_dc_x1[stage][ch] + dcAlpha * st.ms20_dc_y1[stage][ch];
                st.ms20_dc_x1[stage][ch] = rawOut;
                st.ms20_dc_y1[stage][ch] = blocked;
                out = blocked;
            }
        }
        // ----- Model 9: Wavefolder (V1.5.5: 2nd-order ADAA + multi-stage fold fix) -----
        // f(x) = sin(x + b) - sin(b), F1(x) = -cos(x + b) - sin(b)*x, F2(x) = -sin(x + b) - 0.5*sin(b)*x^2
        // Uses HVSE-style 2nd-derivative Taylor fallback + Parker triangle-turnaround limit (x0 ~ x2).
        // Stage 0 drives 1.0..7.5; stages >= 1 drive 1.0..2.35 (> pi/2) so 2x/4x/8x genuinely fold.
        else if (m == 9)
        {
            constexpr double kEps = 1.0e-4;
            const double resNorm = juce::jlimit(0.0, 1.0,
                static_cast<double>(juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.0f, 1.0f)));
            const double gainStage0 = 1.0 + 6.5 * resNorm;  // 1.0 .. 7.5
            const double gainNext   = 1.0 + 1.35 * resNorm; // 1.0 .. 2.35 (> pi/2 at high drive)

            static constexpr double kBiasTab[4] = { 0.06, 0.00, 0.12, 0.04 };
            const double bias = kBiasTab[juce::jlimit(0, 3, st.filterType)];
            const double sinB = std::sin(bias);

            auto evalF  = [bias, sinB](double u) noexcept { return std::sin(u + bias) - sinB; };
            auto evalF1 = [bias, sinB](double u) noexcept { return -std::cos(u + bias) - sinB * u; };
            auto evalF2 = [bias, sinB](double u) noexcept { return -std::sin(u + bias) - 0.5 * sinB * u * u; };
            auto evalG  = [&](double a, double b) noexcept -> double
            {
                const double dx = a - b;
                if (std::abs(dx) < kEps)
                {
                    const double xm = 0.5 * (a + b);
                    return evalF1(xm) + (dx * dx * (1.0 / 24.0)) * std::cos(xm + bias);
                }
                return (evalF2(a) - evalF2(b)) / dx;
            };

            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float hp = (out - (2.0f * st.R + st.g) * st.s1[stage][ch]
                               - st.s2[stage][ch]) * st.h;
                const float bp = st.g * hp + st.s1[stage][ch];
                const float lp = st.g * bp + st.s2[stage][ch];
                st.s1[stage][ch] = st.g * hp + bp;
                st.s2[stage][ch] = st.g * bp + lp;

                float svf_out;
                if      (st.filterType == 0) svf_out = lp;
                else if (st.filterType == 1) svf_out = bp;
                else if (st.filterType == 2) svf_out = hp;
                else                         svf_out = lp + hp;

                const double stageGain = (stage == 0) ? gainStage0 : gainNext;
                const double x0 = static_cast<double>(svf_out) * stageGain;
                const double x1 = st.wf_x_z1[stage][ch];
                const double x2 = st.wf_x_z2[stage][ch];
                const double g0 = evalG(x0, x1);
                const double g1 = st.wf_g_z1[stage][ch];

                const double d02 = x0 - x2;
                double folded;
                if (std::abs(d02) < kEps)
                {
                    const double xb = 0.5 * (x0 + x2);
                    const double d  = xb - x1;
                    if (std::abs(d) < kEps)
                        folded = evalF(0.5 * (xb + x1));
                    else
                        folded = (2.0 / d) * (evalF1(xb) - evalG(xb, x1));
                }
                else
                {
                    folded = 2.0 * (g0 - g1) / d02;
                }

                st.wf_x_z2[stage][ch] = x1;
                st.wf_x_z1[stage][ch] = x0;
                st.wf_g_z1[stage][ch] = g0;

                out = static_cast<float>(folded);
            }
        }
        // ----- Model 16: EDP Wasp CMOS (V1.5.7: ZDF-NR asymmetric CMOS + DC blocker) -----
        // C1-continuous monotonic asymmetric saturation models CD4007/CD4069 unipolar rails
        // inside the instantaneous BP feedback loop; 3.5 Hz DC blocker removes offset drift.
        else if (m == 16)
        {
            auto waspSat = [](float v, float& outDeriv) noexcept -> float
            {
                if (v >= 0.0f)
                {
                    const float d = 1.0f + 2.2f * v;
                    outDeriv = 1.0f / (d * d);
                    return v / d;
                }
                const float d = 1.0f - 1.1f * v;
                outDeriv = 1.0f / (d * d);
                return v / d;
            };

            const float inv1g2 = 1.0f / (1.0f + st.g * st.g);
            const float A = 2.0f * st.R * st.g * inv1g2;
            const float dcAlpha = st.ms20DcAlpha;

            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                float& s1 = st.s1[stage][ch];
                float& s2 = st.s2[stage][ch];
                const float B = (st.g * out + s1 - st.g * s2) * inv1g2;

                float bp = B / (1.0f + A);
                float bpSat = 0.0f;
                for (int nr = 0; nr < 6; ++nr)
                {
                    float deriv = 1.0f;
                    bpSat = waspSat(bp, deriv);
                    const float fVal = bp + A * bpSat - B;
                    const float fPrime = 1.0f + A * deriv;
                    const float dbp = fVal / fPrime;
                    bp -= dbp;
                    if (std::abs(dbp) < 1.0e-6f)
                    {
                        bpSat = waspSat(bp, deriv);
                        break;
                    }
                }

                const float hp = (out - 2.0f * st.R * bpSat - st.g * s1 - s2) * inv1g2;
                const float lp = st.g * bp + s2;
                s1 = st.g * hp + bp;
                s2 = st.g * bp + lp;

                float rawOut;
                if (st.filterType == 0)      rawOut = lp;
                else if (st.filterType == 1) rawOut = bp;
                else if (st.filterType == 2) rawOut = hp;
                else                         rawOut = lp + hp;

                // 3.5 Hz DC blocker removes asymmetric CMOS DC shift (shared with Model 7 exclusively)
                const float blocked = rawOut - st.ms20_dc_x1[stage][ch] + dcAlpha * st.ms20_dc_y1[stage][ch];
                st.ms20_dc_x1[stage][ch] = rawOut;
                st.ms20_dc_y1[stage][ch] = blocked;
                out = blocked;
            }
        }
        // ----- Model 23: Waveguide Mesh (V1.5.9: cubic Lagrange FIR + stage detune + HF damp) -----
        else if (m == 23)
        {
            const float sr = static_cast<float>(st.sampleRate);
            const float maxDelay = static_cast<float>(TptFilterState::kCombBufMask - 3);
            const float targetDelay = juce::jlimit(2.0f, maxDelay,
                sr / juce::jlimit(20.0f, 20000.0f, st.smoothedDigitalCutoff));
            if (st.combDelaySmoothed[ch] <= 0.0f)
                st.combDelaySmoothed[ch] = targetDelay;
            else
                st.combDelaySmoothed[ch] += st.combDelayCoef * (targetDelay - st.combDelaySmoothed[ch]);

            const float baseDelay = juce::jlimit(2.0f, maxDelay, st.combDelaySmoothed[ch]);
            const float fb = juce::jmap(juce::jlimit(0.1f, 10.0f, st.currentResVal), 0.1f, 10.0f, 0.0f, 0.99f);
            const float dampAlpha = st.combDampMetalAlpha;
            const float dampOneMinus = 1.0f - dampAlpha;

            static constexpr float kWgStageDetune[8] = {
                1.000f, 1.011f, 0.991f, 1.017f, 0.986f, 1.007f, 0.995f, 1.014f
            };

            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float delaySamples = juce::jlimit(2.0f, maxDelay, baseDelay * kWgStageDetune[stage & 7]);
                const int dInt = juce::jlimit(2, TptFilterState::kCombBufMask - 3,
                    static_cast<int>(std::floor(delaySamples)));
                const float mu = delaySamples - static_cast<float>(dInt);

                const float c_m1 = -mu * (mu - 1.0f) * (mu - 2.0f) * (1.0f / 6.0f);
                const float c_0  =  (mu + 1.0f) * (mu - 1.0f) * (mu - 2.0f) * 0.5f;
                const float c_1  = -(mu + 1.0f) * mu * (mu - 2.0f) * 0.5f;
                const float c_2  =  (mu + 1.0f) * mu * (mu - 1.0f) * (1.0f / 6.0f);

                const int w = st.combWriteIdx[stage][ch];
                const auto& buf = st.combBuffer[stage][ch];
                const float wgDelayed = c_m1 * buf[(w - (dInt - 1)) & TptFilterState::kCombBufMask]
                                      + c_0  * buf[(w - dInt)       & TptFilterState::kCombBufMask]
                                      + c_1  * buf[(w - (dInt + 1)) & TptFilterState::kCombBufMask]
                                      + c_2  * buf[(w - (dInt + 2)) & TptFilterState::kCombBufMask];

                // SVF scattering
                const float hp = (wgDelayed - (2.0f * st.R + st.g) * st.s1[stage][ch]
                    - st.s2[stage][ch]) * st.h;
                const float bp = st.g * hp + st.s1[stage][ch];
                const float scattered = st.g * bp + st.s2[stage][ch];
                st.s1[stage][ch] = st.g * hp + bp;
                st.s2[stage][ch] = st.g * bp + scattered;

                // Subtle HF absorption prevents harsh buildup at long Decay
                st.combDampState[stage][ch] += dampOneMinus * (scattered - st.combDampState[stage][ch]);
                const float dampedScat = 0.82f * scattered + 0.18f * st.combDampState[stage][ch];

                const float excitation = out + dampedScat * fb;
                st.combBuffer[stage][ch][w] = std::tanh(excitation);
                st.combWriteIdx[stage][ch] = (w + 1) & TptFilterState::kCombBufMask;

                if (st.filterType == 0) out = scattered;
                else                    out = out * 0.5f + scattered * 0.5f;
            }
        }

        return out;
    }

} // namespace TptFilter_SVF