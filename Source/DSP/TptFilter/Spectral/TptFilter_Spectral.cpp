// ==========================================
// TptFilter/Spectral/TptFilter_Spectral.cpp
// Model 8,11,24,25,26
// ==========================================
#include "TptFilter_Spectral.h"
#include <cmath>
#include <algorithm>

namespace TptFilter_Spectral
{

    void updateCoeffs(TptFilterState& st)
    {
        const float fc = st.smoothedDigitalCutoff;
        const float res = st.currentResVal;

        // ----- Model 8: All-Pass Phaser (V1.5.4: closed-form ZDF + Warm/Wide) -----
        if (st.filterModel == 8)
        {
            const float sr = static_cast<float>(st.sampleRate);
            const float maxSafeFreq = sr * 0.45f;
            static constexpr float kStaggerOct[16] = {
                -0.18f,  0.11f, -0.05f,  0.20f,
                -0.14f,  0.04f, -0.22f,  0.15f,
                -0.09f,  0.18f, -0.02f,  0.12f,
                -0.19f,  0.07f, -0.11f,  0.22f
            };
            const bool useStagger = (st.filterType == 2 || st.filterType == 3);
            const bool useWide    = (st.filterType == 3);

            for (int ch = 0; ch < 2; ++ch)
            {
                const float chMult = useWide ? ((ch == 0) ? 0.907519f : 1.101905f) : 1.0f; // +/- 0.14 oct
                for (int k = 0; k < 16; ++k)
                {
                    const float stMult = useStagger ? std::pow(2.0f, kStaggerOct[k]) : 1.0f;
                    const float sfc = std::clamp(fc * stMult * chMult, 20.0f, maxSafeFreq);
                    const float wd = juce::MathConstants<float>::pi * sfc / sr;
                    const float g = std::tan(wd);
                    st.ap_G[ch][k] = g / (1.0f + g);
                    st.ap_inv[ch][k] = 1.0f / (1.0f + g);
                }
            }
        }
        // ----- Model 11: Phase Shift / Disperser (V1.5.5: high-Q focus at low Spread) -----
        // Low Spread concentrates all stages tightly near fc at higher Q for punchy laser zaps;
        // high Spread fans stages across +/-1.6 oct at gentler Q across the selected pattern.
        else if (st.filterModel == 11)
        {
            const float maxSafeFreq = static_cast<float>(st.sampleRate) * 0.45f;
            const float spreadNorm = juce::jlimit(0.0f, 1.0f,
                juce::jmap(res, 0.1f, 10.0f, 0.0f, 1.0f));
            const float spreadOct = spreadNorm * 1.6f;
            const float q = juce::jmap(spreadNorm, 0.0f, 1.0f, 3.2f, 0.95f);

            static constexpr float randOffsets[16] = {
                 0.000f,  0.618f, -0.382f,  0.854f,
                -0.146f,  0.472f, -0.764f,  0.236f,
                 0.944f, -0.528f,  0.090f, -0.910f,
                 0.708f, -0.292f,  0.562f, -0.438f
            };

            const int stages = juce::jlimit(1, 16, st.currentStages);
            for (int k = 0; k < stages; ++k)
            {
                float st_fc = fc;
                switch (st.filterType)
                {
                    case 0: // Lin
                    {
                        const float offset_lin = (stages > 1)
                            ? (static_cast<float>(k) / static_cast<float>(stages - 1)) * 2.0f - 1.0f
                            : 0.0f;
                        st_fc = fc + offset_lin * fc * spreadNorm * 0.65f;
                        break;
                    }
                    case 1: // Log
                    {
                        const float offset = (stages > 1)
                            ? (static_cast<float>(k) / static_cast<float>(stages - 1)) * 2.0f - 1.0f
                            : 0.0f;
                        st_fc = fc * std::pow(2.0f, offset * spreadOct);
                        break;
                    }
                    case 2: // Mirror
                    {
                        const float sign = ((k & 1) == 0) ? 1.0f : -1.0f;
                        const float magK = (stages > 1)
                            ? static_cast<float>((k / 2) + 1) / static_cast<float>((stages + 1) / 2)
                            : 0.0f;
                        st_fc = fc * std::pow(2.0f, sign * magK * spreadOct);
                        break;
                    }
                    default: // Rand
                        st_fc = fc * std::pow(2.0f, randOffsets[k % 16] * spreadOct);
                        break;
                }

                st_fc = std::clamp(st_fc, 20.0f, maxSafeFreq);
                const float wd = juce::MathConstants<float>::pi * st_fc / static_cast<float>(st.sampleRate);
                const float tgtG = std::tan(wd);
                st.kilo_target_g[k] = tgtG;
                st.kilo_R[k] = 1.0f / (2.0f * q);
                if (!st.kiloHasPrevG)
                {
                    st.kilo_g[k] = tgtG;
                }
            }
            st.kiloHasPrevG = true;
        }
        // ----- Model 24: Bode Shifter (V1.6.0: precomputed shiftHz + 0 Hz snap) -----
        else if (st.filterModel == 24)
        {
            const float logMin    = std::log10(20.0f);
            const float logMax    = std::log10(20000.0f);
            const float logCenter = (logMin + logMax) * 0.5f;
            const float logCutoff = std::log10(juce::jlimit(20.0f, 20000.0f, fc));
            float normalized = (logCutoff < logCenter)
                ? (logCutoff - logCenter) / (logCenter - logMin)
                : (logCutoff - logCenter) / (logMax - logCenter);
            if (std::abs(normalized) < 0.005f)
                normalized = 0.0f; // clean 0 Hz deadzone snap near center
            st.bodeShiftHz = normalized * 1000.0f;
            st.bodePhaseInc = juce::MathConstants<float>::twoPi
                * st.bodeShiftHz / static_cast<float>(st.sampleRate);
        }
        // ----- Model 25: Z-Plane 2D Morph (V1.6.0: 4 maps + log-domain interp) -----
        else if (st.filterModel == 25)
        {
            const float sr = static_cast<float>(st.sampleRate);
            const float maxSafeFreq = sr * 0.45f;
            const float xv = std::clamp(juce::jmap(std::log10(std::max(20.0f, fc)),
                std::log10(20.0f), std::log10(20000.0f), 0.0f, 1.0f), 0.0f, 1.0f);
            const float yv = std::clamp(juce::jmap(res, 0.1f, 10.0f, 0.0f, 1.0f), 0.0f, 1.0f);
            const int mapIdx = juce::jlimit(0, 3, st.slopeIdx);

            const float wA = (1.0f - xv) * (1.0f - yv);
            const float wB = xv * (1.0f - yv);
            const float wC = (1.0f - xv) * yv;
            const float wD = xv * yv;

            for (int k = 0; k < 7; ++k)
            {
                const float logFc = wA * std::log(TptFilterState::ZPlaneMaps::fA[mapIdx][k])
                                  + wB * std::log(TptFilterState::ZPlaneMaps::fB[mapIdx][k])
                                  + wC * std::log(TptFilterState::ZPlaneMaps::fC[mapIdx][k])
                                  + wD * std::log(TptFilterState::ZPlaneMaps::fD[mapIdx][k]);
                const float logQ  = wA * std::log(TptFilterState::ZPlaneMaps::qA[mapIdx][k])
                                  + wB * std::log(TptFilterState::ZPlaneMaps::qB[mapIdx][k])
                                  + wC * std::log(TptFilterState::ZPlaneMaps::qC[mapIdx][k])
                                  + wD * std::log(TptFilterState::ZPlaneMaps::qD[mapIdx][k]);

                st.zp_fc[k] = std::clamp(std::exp(logFc), 20.0f, maxSafeFreq);
                st.zp_q[k]  = std::max(0.5f, std::exp(logQ));

                const float wd = juce::MathConstants<float>::pi * st.zp_fc[k] / sr;
                const float tgtG = std::tan(wd);
                st.zp_target_g[k] = tgtG;
                st.zplaneCoeffs[k].R = 1.0f / (2.0f * st.zp_q[k]);
                if (!st.zpHasPrevG)
                {
                    st.zplaneCoeffs[k].g = tgtG;
                }
            }
            st.zpHasPrevG = true;
        }
    }

    float processSample(int channel, float x, TptFilterState& st)
    {
        float out = x;
        const int m = st.filterModel;
        const int ch = channel;

        // ----- Model 8: All-Pass Phaser (V1.5.4: closed-form ZDF + NR feedback sat) -----
        // N-stage 1st-order TPT APF chain: y_N = alpha*u + beta (|alpha| < 1).
        // Solving y_N - alpha*fb*sat(y_N) = alpha*x + beta guarantees global convergence
        // because |alpha*fb| < 0.95 -> F'(y_N) > 0.05 always.
        //   Type 0 (+FB):  classic ZDF phaser
        //   Type 1 (-FB):  hollow ZDF phaser
        //   Type 2 (Warm): +FB + stage stagger + subtle asymmetric OTA saturation
        //   Type 3 (Wide): -FB + stage stagger + stereo L/R offset (+/-0.14 oct)
        if (m == 8)
        {
            const int stages = juce::jlimit(1, 16, st.currentStages);
            float fb = juce::jmap(juce::jlimit(0.1f, 10.0f, st.currentResVal), 0.1f, 10.0f, 0.0f, 0.95f);
            if (st.filterType == 1 || st.filterType == 3) fb = -fb;

            const bool isWarm = (st.filterType == 2);
            constexpr float kWarmBias = 0.05f;
            constexpr float kWarmTanhBias = 0.04995837f; // std::tanh(0.05f)

            float alpha = 1.0f;
            float beta = 0.0f;
            for (int stage = 0; stage < stages; ++stage)
            {
                const float G = st.ap_G[ch][stage];
                const float c = 2.0f * G - 1.0f;
                const float S = st.ap_s[stage][ch] * st.ap_inv[ch][stage];
                alpha = c * alpha;
                beta  = c * beta + 2.0f * S;
            }

            const float rhs = alpha * out + beta;
            const float kfb = alpha * fb;
            float y = rhs / std::max(0.05f, 1.0f - kfb);
            float satY = 0.0f;
            for (int nr = 0; nr < 6; ++nr)
            {
                const float t = isWarm ? std::tanh(y + kWarmBias) : std::tanh(y);
                satY = isWarm ? (t - kWarmTanhBias) : t;
                const float sech2 = 1.0f - t * t;
                const float fVal = y - kfb * satY - rhs;
                const float fPrime = 1.0f - kfb * sech2;
                const float dy = fVal / std::max(0.05f, fPrime);
                y -= dy;
                if (std::abs(dy) < 1.0e-6f)
                {
                    satY = isWarm ? (std::tanh(y + kWarmBias) - kWarmTanhBias) : std::tanh(y);
                    break;
                }
            }

            float sig = out + fb * satY;
            for (int stage = 0; stage < stages; ++stage)
            {
                const float G = st.ap_G[ch][stage];
                const float v = (sig - st.ap_s[stage][ch]) * G;
                const float lp = v + st.ap_s[stage][ch];
                st.ap_s[stage][ch] = lp + v;
                sig = 2.0f * lp - sig;
            }
            out = (out + sig) * 0.5f;
        }
        // ----- Model 11: Phase Shift / Disperser (per-sample g smoothing) -----
        else if (st.filterModel == 11)
        {
            const int stages = juce::jlimit(1, 16, st.currentStages);
            const float smooth = st.kiloSmoothCoef;
            for (int stage = 0; stage < stages; ++stage)
            {
                float cur_g = st.kilo_g[stage];
                cur_g += smooth * (st.kilo_target_g[stage] - cur_g);
                st.kilo_g[stage] = cur_g;
                const float cur_R = st.kilo_R[stage];
                const float cur_h = 1.0f / (1.0f + 2.0f * cur_R * cur_g + cur_g * cur_g);

                const float hp = (out - (2.0f * cur_R + cur_g) * st.kilo_s1[stage][ch]
                    - st.kilo_s2[stage][ch]) * cur_h;
                const float bp = cur_g * hp + st.kilo_s1[stage][ch];
                const float lp = cur_g * bp + st.kilo_s2[stage][ch];
                st.kilo_s1[stage][ch] = cur_g * hp + bp;
                st.kilo_s2[stage][ch] = cur_g * bp + lp;
                out = lp - 2.0f * cur_R * bp + hp;
            }
        }
        // ----- Model 24: Bode Frequency Shifter (V1.6.0: precomputed shift + DC blocker) -----
        else if (m == 24)
        {
            const float fb = juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.0f, 0.95f);
            // 3.5 Hz DC blocker on feedback loop prevents low-end buildup at high Fdbk
            const float fbPrev = st.bodeOutPrev[ch];
            const float fbClean = fbPrev - st.bodeDcX1[ch] + st.ms20DcAlpha * st.bodeDcY1[ch];
            st.bodeDcX1[ch] = fbPrev;
            st.bodeDcY1[ch] = fbClean;
            const float fb_in = std::tanh(out + fb * fbClean);

            float sA = fb_in;
            float in_B = fb_in;
            for (int i = 0; i < 4; ++i)
            {
                const float a2 = st.hilbertCoeffsA[i];
                const float yA = a2 * (sA + st.hilbertAy2[i][ch]) - st.hilbertAx2[i][ch];
                st.hilbertAx2[i][ch] = st.hilbertAx1[i][ch];
                st.hilbertAx1[i][ch] = sA;
                st.hilbertAy2[i][ch] = st.hilbertAy1[i][ch];
                st.hilbertAy1[i][ch] = yA;
                sA = yA;

                const float b2 = st.hilbertCoeffsB[i];
                const float yB = b2 * (in_B + st.hilbertBy2[i][ch]) - st.hilbertBx2[i][ch];
                st.hilbertBx2[i][ch] = st.hilbertBx1[i][ch];
                st.hilbertBx1[i][ch] = in_B;
                st.hilbertBy2[i][ch] = st.hilbertBy1[i][ch];
                st.hilbertBy1[i][ch] = yB;
                in_B = yB;
            }
            const float in_A = st.hilbertDelayA[ch];
            st.hilbertDelayA[ch] = sA;

            st.bodePhase[ch] += st.bodePhaseInc;
            if (st.bodePhase[ch] > juce::MathConstants<float>::twoPi)
                st.bodePhase[ch] -= juce::MathConstants<float>::twoPi;
            if (st.bodePhase[ch] < 0.0f)
                st.bodePhase[ch] += juce::MathConstants<float>::twoPi;

            const float oscCos = std::cos(st.bodePhase[ch]);
            const float oscSin = std::sin(st.bodePhase[ch]);

            const float shifted = (st.filterType == 0)
                ? (in_A * oscCos + in_B * oscSin)   // Up: +shiftHz
                : (in_A * oscCos - in_B * oscSin);  // Down: -shiftHz

            st.bodeOutPrev[ch] = shifted;
            out = shifted;
        }
        // ----- Model 25: Z-Plane 2D Morph (V1.6.0: smoothed g + unity-peak BP) -----
        else if (m == 25)
        {
            const float smooth = st.kiloSmoothCoef;
            if (st.filterType == 1 || st.filterType == 3)
            {
                const float original = out;
                float sum = 0.0f;
                for (int stage = 0; stage < 7; ++stage)
                {
                    float cur_g = st.zplaneCoeffs[stage].g;
                    cur_g += smooth * (st.zp_target_g[stage] - cur_g);
                    st.zplaneCoeffs[stage].g = cur_g;
                    const float cur_R = st.zplaneCoeffs[stage].R;
                    const float cur_h = 1.0f / (1.0f + 2.0f * cur_R * cur_g + cur_g * cur_g);

                    const float hp = (original - (2.0f * cur_R + cur_g) * st.zplane_s1[stage][ch]
                        - st.zplane_s2[stage][ch]) * cur_h;
                    const float bp = cur_g * hp + st.zplane_s1[stage][ch];
                    const float lp = cur_g * bp + st.zplane_s2[stage][ch];
                    st.zplane_s1[stage][ch] = cur_g * hp + bp;
                    st.zplane_s2[stage][ch] = cur_g * bp + lp;
                    sum += (st.filterType == 1) ? (2.0f * cur_R * bp) : (lp + hp);
                }
                out = sum * (1.0f / 7.0f);
            }
            else
            {
                for (int stage = 0; stage < 7; ++stage)
                {
                    float cur_g = st.zplaneCoeffs[stage].g;
                    cur_g += smooth * (st.zp_target_g[stage] - cur_g);
                    st.zplaneCoeffs[stage].g = cur_g;
                    const float cur_R = st.zplaneCoeffs[stage].R;
                    const float cur_h = 1.0f / (1.0f + 2.0f * cur_R * cur_g + cur_g * cur_g);

                    const float hp = (out - (2.0f * cur_R + cur_g) * st.zplane_s1[stage][ch]
                        - st.zplane_s2[stage][ch]) * cur_h;
                    const float bp = cur_g * hp + st.zplane_s1[stage][ch];
                    const float lp = cur_g * bp + st.zplane_s2[stage][ch];
                    st.zplane_s1[stage][ch] = cur_g * hp + bp;
                    st.zplane_s2[stage][ch] = cur_g * bp + lp;
                    out = (st.filterType == 0) ? lp : hp;
                }
            }
        }
        // ----- Model 26: Phased Array (V1.6.0: ZDF-NR + normalized mix + Wide stereo) -----
        // Type 0=Blend, 1=Wide (Blend+stereo), 2=Wet, 3=WideWet (backward compatible!)
        else if (m == 26)
        {
            const int stages = juce::jlimit(1, 16, st.currentStages);
            const float fbBase = juce::jmap(juce::jlimit(0.1f, 10.0f, st.currentResVal), 0.1f, 10.0f, 0.0f, 0.55f);
            const bool isWide = (st.filterType == 1 || st.filterType == 3);
            const bool isWet  = (st.filterType == 2 || st.filterType == 3);
            const float chSign = (isWide && ch == 1) ? -1.0f : 1.0f;
            const float inv1pg = 1.0f / (1.0f + st.g);
            const float G = st.ladderG;
            const float c = 2.0f * G - 1.0f;
            // Weight sum of (stage+1)/stages is (stages+1)/2 -> normalize to exact 1.0
            const float normScale = 2.0f / static_cast<float>(stages * (stages + 1));

            float mixedPhase = 0.0f;
            float in_ap = out;
            for (int stage = 0; stage < stages; ++stage)
            {
                const float fb = (((stage & 1) != 0) ? -fbBase : fbBase) * chSign;
                const float S = st.pa_s[stage][ch] * inv1pg;
                const float twoS = 2.0f * S;

                // Solve y - c*tanh(in_ap + fb*y) - 2*S = 0 (|c*fb| < 0.55 -> F' > 0.45 always)
                float y = c * in_ap + twoS;
                float uSat = 0.0f;
                for (int nr = 0; nr < 5; ++nr)
                {
                    uSat = std::tanh(in_ap + fb * y);
                    const float sech2 = 1.0f - uSat * uSat;
                    const float fVal = y - c * uSat - twoS;
                    const float fPrime = 1.0f - c * fb * sech2;
                    const float dy = fVal / std::max(0.1f, fPrime);
                    y -= dy;
                    if (std::abs(dy) < 1.0e-6f)
                    {
                        uSat = std::tanh(in_ap + fb * y);
                        break;
                    }
                }

                const float v = (uSat - st.pa_s[stage][ch]) * G;
                const float lp = v + st.pa_s[stage][ch];
                st.pa_s[stage][ch] = lp + v;
                const float stage_out = 2.0f * lp - uSat;
                mixedPhase += stage_out * static_cast<float>(stage + 1);
                in_ap = std::tanh(stage_out);
            }
            mixedPhase *= normScale;
            out = isWet ? (out - mixedPhase) : ((out + mixedPhase) * 0.5f);
        }

        return out;
    }

} // namespace TptFilter_Spectral