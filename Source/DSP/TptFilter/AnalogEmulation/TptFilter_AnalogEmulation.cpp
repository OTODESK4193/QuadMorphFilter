// ==========================================
// TptFilter/AnalogEmulation/TptFilter_AnalogEmulation.cpp
// Model 5,21,22,27
// ==========================================
#include "TptFilter_AnalogEmulation.h"
#include <cmath>
#include <algorithm>

namespace TptFilter_AnalogEmulation
{

    void updateCoeffs(TptFilterState& st)
    {
        const float fc = st.smoothedDigitalCutoff;
        const float res = st.currentResVal;

        // ----- Model 5: Formant (V1.5.3: 4-band Klatt BW + VTL scaling) -----
        // Cutoff: 20Hz..20kHz -> 0..4 morph across 5 vowels (a, i, u, e, o)
        // Res:    scales Klatt-accurate per-band bandwidths (Q_f = f_eff / bw_eff)
        // Type:   0=Female (1.18), 1=Male/Std (1.00), 2=Child (1.38), 3=Monster (0.72)
        if (st.filterModel == 5)
        {
            float v = juce::jlimit(0.0f, 4.0f,
                juce::jmap(std::log10(fc), std::log10(20.0f), std::log10(20000.0f), 0.0f, 4.0f));
            int   idx = static_cast<int>(v);
            float frac = v - static_cast<float>(idx);
            if (idx >= 4) { idx = 3; frac = 1.0f; }

            const float vtl = TptFilterState::FormantTable::vtlScale[juce::jlimit(0, 3, st.filterType)];
            const float bwScale = std::pow(10.0f,
                juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.35f, -0.75f));
            const float maxSafeFreq = static_cast<float>(st.sampleRate) * 0.45f;

            for (int f = 0; f < 4; ++f)
            {
                const float fBase = TptFilterState::FormantTable::fHz[f][idx]
                    + (TptFilterState::FormantTable::fHz[f][idx + 1] - TptFilterState::FormantTable::fHz[f][idx]) * frac;
                const float bwBase = TptFilterState::FormantTable::bwHz[f][idx]
                    + (TptFilterState::FormantTable::bwHz[f][idx + 1] - TptFilterState::FormantTable::bwHz[f][idx]) * frac;

                const float fEff = juce::jlimit(20.0f, maxSafeFreq, fBase * vtl);
                const float bwEff = juce::jmax(15.0f, bwBase * vtl * bwScale);
                const float qEff = juce::jlimit(1.0f, 45.0f, fEff / bwEff);

                const float wd = juce::MathConstants<float>::pi * fEff / static_cast<float>(st.sampleRate);
                st.form_g[f] = std::tan(wd);
                st.form_R[f] = 1.0f / (2.0f * qEff);
                st.form_h[f] = 1.0f / (1.0f + 2.0f * st.form_R[f] * st.form_g[f]
                    + st.form_g[f] * st.form_g[f]);
            }
        }
        // ----- Model 21: Vactrol LPG (V1.5.9: Buchla 292 precomputed CdS decay) -----
        else if (st.filterModel == 21)
        {
            const float sr = static_cast<float>(st.sampleRate);
            st.lpgTargetEnv = juce::jlimit(0.0f, 1.0f, std::log10(std::max(20.0f, fc) / 20.0f) / 3.0f);

            static constexpr float attackTimeTable[3] = { 0.001f, 0.005f, 0.020f };
            const float attackTime = attackTimeTable[juce::jlimit(0, 2, st.slopeIdx)];
            const float releaseTime = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.05f, 2.0f);
            st.lpgAttackCoef      = 1.0f - std::exp(-1.0f / (attackTime * sr));
            st.lpgReleaseCoef     = 1.0f - std::exp(-1.0f / (releaseTime * sr));
            st.lpgTailReleaseCoef = 1.0f - std::exp(-1.0f / (releaseTime * 3.2f * sr));
        }
        // ----- Model 22: Modal Resonator (V1.5.9: Nyquist fade-out + unity BP) -----
        else if (st.filterModel == 22)
        {
            const float sr = static_cast<float>(st.sampleRate);
            const float nyqFadeStart = sr * 0.38f;
            const float nyqLimit     = sr * 0.45f;
            const float baseFreq = std::clamp(fc, 20.0f, nyqLimit);
            const float inharmonicity = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 1.0f, 2.5f);

            static constexpr float qBaseTable[3] = { 5.0f, 15.0f, 50.0f };
            const float qBase = qBaseTable[juce::jlimit(0, 2, st.slopeIdx)];

            for (int b = 0; b < TptFilterState::numModalBands; ++b)
            {
                const float rawFreq = baseFreq * std::pow(static_cast<float>(b + 1), inharmonicity);
                const float baseWeight = 1.0f / std::sqrt(static_cast<float>(b + 1));
                float fade = 1.0f;
                if (rawFreq >= nyqLimit)          fade = 0.0f;
                else if (rawFreq > nyqFadeStart)  fade = (nyqLimit - rawFreq) / (nyqLimit - nyqFadeStart);
                st.modal_gain[b] = baseWeight * fade;

                const float bFreq = std::clamp(rawFreq, 20.0f, nyqLimit);
                const float wd = juce::MathConstants<float>::pi * bFreq / sr;
                st.modal_g[b] = std::tan(wd);
                const float q = std::max(0.5f, qBase / std::sqrt(static_cast<float>(b + 1)));
                st.modal_R[b] = 1.0f / (2.0f * q);
                st.modal_h[b] = 1.0f / (1.0f + 2.0f * st.modal_R[b] * st.modal_g[b]
                    + st.modal_g[b] * st.modal_g[b]);
            }
        }
        // ----- Model 27: Nyquist Anti-alias (V1.6.1: Butterworth + Clean/Warm/Bright) -----
        // Ascending-Q Butterworth poles (orders 4/8/12/16 = 24/48/72/96 dB/oct).
        // Pure TPT-BLT keeps passband dead flat and drives Nyquist stopband to -inf.
        // Type: 0=Clean, 1=Warm (soft-knee tanh rounding), 2=Bright (crisper corner Q).
        else if (st.filterModel == 27)
        {
            const float sr = static_cast<float>(st.sampleRate);
            const float safeFc = std::clamp(fc, 20.0f, sr * 0.45f);
            const float g = std::tan(juce::MathConstants<float>::pi * safeFc / sr);
            const int stages = juce::jlimit(2, 8, st.currentStages);
            const int order = stages * 2;
            const float resNorm = juce::jlimit(0.0f, 1.0f, (res - 0.1f) * (1.0f / 9.9f));
            const float qRes = std::pow(resNorm, 1.4f);

            st.aa_g = g;
            for (int k = 0; k < stages; ++k)
            {
                const int pIdx = (stages - 1) - k;
                const float theta = juce::MathConstants<float>::pi
                    * (2.0f * static_cast<float>(pIdx) + 1.0f) / (2.0f * static_cast<float>(order));
                float q = 1.0f / (2.0f * std::sin(theta));
                if (k == stages - 1)
                {
                    if (st.filterType == 0)      q *= (1.0f + 3.2f * qRes);
                    else if (st.filterType == 1) q *= (1.0f + 2.2f * qRes);
                    else                         q *= (1.18f + 3.8f * qRes);
                    q = std::min(24.0f, q);
                }
                else if (st.filterType == 2 && k == stages - 2)
                {
                    q = std::min(18.0f, q * (1.08f + 1.0f * qRes));
                }
                const float R = 1.0f / (2.0f * q);
                st.aa_R[k] = R;
                st.aa_h[k] = 1.0f / (1.0f + 2.0f * R * g + g * g);
            }
        }
    }

    float processSample(int channel, float x, TptFilterState& st)
    {
        float out = x;
        const int m = st.filterModel;
        const int ch = channel;

        // ----- Model 5: Formant (Vowel, V1.5.3: 4-band coherent unity-peak BP + soft sat) -----
        if (m == 5)
        {
            constexpr float kSatDrive = 0.9f;
            constexpr float kInvSatDrive = 1.0f / kSatDrive;
            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float stage_in = out;
                float out_formant = 0.0f;
                for (int f = 0; f < 4; ++f)
                {
                    const float hp = (stage_in
                        - (2.0f * st.form_R[f] + st.form_g[f]) * st.form_s1[f][ch]
                        - st.form_s2[f][ch]) * st.form_h[f];
                    const float bp = st.form_g[f] * hp + st.form_s1[f][ch];
                    const float lp = st.form_g[f] * bp + st.form_s2[f][ch];
                    st.form_s1[f][ch] = st.form_g[f] * hp + bp;
                    st.form_s2[f][ch] = st.form_g[f] * bp + lp;

                    // Unity-peak BP (2*R*bp) preserves Klatt spectral tilt regardless of band Q.
                    out_formant += (2.0f * st.form_R[f] * bp) * TptFilterState::FormantTable::gains[f];
                }
                out = std::tanh(out_formant * kSatDrive) * kInvSatDrive;
            }
        }
        // ----- Model 21: Vactrol LPG (V1.5.9: Both / LP / VCA + nonlinear CdS tail) -----
        else if (m == 21)
        {
            const float targetEnv = st.lpgTargetEnv;
            float env = st.lpgEnv[ch];
            // State-dependent 2-stage CdS decay: fast drop when bright, lingering tail when dark
            const float relCoef = st.lpgTailReleaseCoef + env * (st.lpgReleaseCoef - st.lpgTailReleaseCoef);
            const float coef = (targetEnv > env) ? st.lpgAttackCoef : relCoef;
            env = juce::jlimit(0.0f, 1.0f, env + coef * (targetEnv - env));
            st.lpgEnv[ch] = env;

            const float vcaGain = env * env + 0.001f;
            if (st.filterType == 2) // VCA mode
            {
                out = std::tanh(out * 1.05f) * (1.0f / 1.05f) * vcaGain;
            }
            else
            {
                const float sr = static_cast<float>(st.sampleRate);
                const float lpgFc = juce::jlimit(20.0f, std::min(15000.0f, sr * 0.45f),
                    20.0f * std::pow(1000.0f, env));
                const float lpgG = std::tan(juce::MathConstants<float>::pi * lpgFc / sr);
                const float lpgQ = 0.55f + 0.40f * env;
                const float lpgR = 1.0f / (2.0f * lpgQ);
                const float lpgH = 1.0f / (1.0f + 2.0f * lpgR * lpgG + lpgG * lpgG);

                const float hp = (out - (2.0f * lpgR + lpgG) * st.s1[0][ch] - st.s2[0][ch]) * lpgH;
                const float bp = lpgG * hp + st.s1[0][ch];
                const float lp = lpgG * bp + st.s2[0][ch];
                st.s1[0][ch] = lpgG * hp + bp;
                st.s2[0][ch] = lpgG * bp + lp;

                const float lpSat = std::tanh(lp * 1.05f) * (1.0f / 1.05f);
                out = (st.filterType == 1) ? (lpSat * (0.35f + 0.65f * env)) // LP mode
                                           : (lpSat * vcaGain);              // Both (default, backward compatible)
            }
        }
        // ----- Model 22: Modal Resonator (V1.5.9: unity BP + Nyquist fade + stereo spread) -----
        else if (m == 22)
        {
            float modalMix = 0.0f;
            for (int b = 0; b < TptFilterState::numModalBands; ++b)
            {
                const float gain = st.modal_gain[b];
                if (gain <= 0.0f) continue;

                const float hp = (out - (2.0f * st.modal_R[b] + st.modal_g[b]) * st.modal_s1[b][ch]
                    - st.modal_s2[b][ch]) * st.modal_h[b];
                const float bp = st.modal_g[b] * hp + st.modal_s1[b][ch];
                const float lp = st.modal_g[b] * bp + st.modal_s2[b][ch];
                st.modal_s1[b][ch] = st.modal_g[b] * hp + bp;
                st.modal_s2[b][ch] = st.modal_g[b] * bp + lp;

                // Odd/even subtle stereo spread (mono sum = exactly 1.0)
                const float sgn = ((b & 1) == 0) ? 1.0f : -1.0f;
                const float panGain = (ch == 0) ? (1.0f + sgn * 0.35f) : (1.0f - sgn * 0.35f);
                modalMix += (2.0f * st.modal_R[b] * bp) * gain * panGain;
            }
            if (st.filterType == 0)      out = modalMix;
            else if (st.filterType == 1) out = out * 0.5f + modalMix;
            else if (st.filterType == 2) out = out * 0.5f - modalMix;
            else                         out = std::tanh(modalMix * 2.0f);
        }
        // ----- Model 27: Nyquist Anti-alias (V1.6.1: precomputed Butterworth + Clean/Warm/Bright) -----
        else if (m == 27)
        {
            const float aa_g = st.aa_g;
            const int aa_stages = juce::jlimit(2, 8, st.currentStages);
            if (st.filterType == 1) // Warm: soft-knee rounding into the brickwall
                out = std::tanh(out * 1.25f) * (1.0f / 1.25f);
            for (int stage = 0; stage < aa_stages; ++stage)
            {
                const float aa_R = st.aa_R[stage];
                const float aa_h = st.aa_h[stage];
                const float hp = (out - (2.0f * aa_R + aa_g) * st.aa_s1[stage][ch]
                    - st.aa_s2[stage][ch]) * aa_h;
                const float bp = aa_g * hp + st.aa_s1[stage][ch];
                const float lp = aa_g * bp + st.aa_s2[stage][ch];
                st.aa_s1[stage][ch] = aa_g * hp + bp;
                st.aa_s2[stage][ch] = aa_g * bp + lp;
                out = lp;
            }
            if (st.filterType == 1) // Warm: velvety post-brickwall rounding
                out = std::tanh(out * 1.25f) * (1.0f / 1.25f);
        }

        return out;
    }

} // namespace TptFilter_AnalogEmulation