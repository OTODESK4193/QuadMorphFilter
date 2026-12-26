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
        // ----- Model 27: Nyquist Anti-alias -----
        // 超急峻なLPFをカスケードSVFで構成する。電子音楽的な「デジタルらしい切り捨て」サウンド。
        // Cutoff: カットオフ周波数（ナイキスト付近まで設定可能）
        // Res:    各段のQ（フィルター特性）。小=Butterworth的, 大=ピーキー（カットオフ付近が盛り上がる）
        //   Q = 0.5(res=0.1) 〜 3.0(res=10) にマップ
        //   Q=0.707=Butterworthが各段最もフラットな通過域を持つ
        // Slope:  段数（急峻さ）
        //   Slope 0 = 2段 (24 dB/oct)
        //   Slope 1 = 4段 (48 dB/oct, 旧デフォルト)
        //   Slope 2 = 6段 (72 dB/oct)
        //   Slope 3 = 8段 (96 dB/oct)
        else if (m == 27)
        {
            float aa_g = st.g;
            // Reso → Q: 各段のキャラクターを制御（0.5=Bessel的, 0.707=Butterworth, 3.0=ピーキー）
            float aa_Q = juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.5f, 3.0f);
            float aa_R = 1.0f / (2.0f * aa_Q);
            float aa_h = 1.0f / (1.0f + 2.0f * aa_R * aa_g + aa_g * aa_g);
            // currentStages はsetSlope()で Slope 0→2, 1→4, 2→6, 3→8 に設定済み
            const int aa_stages = juce::jlimit(2, 8, st.currentStages);
            for (int stage = 0; stage < aa_stages; ++stage)
            {
                float hp = (out - (2.0f * aa_R + aa_g) * st.aa_s1[stage][ch]
                    - st.aa_s2[stage][ch]) * aa_h;
                float bp = aa_g * hp + st.aa_s1[stage][ch];
                float lp = aa_g * bp + st.aa_s2[stage][ch];
                st.aa_s1[stage][ch] = aa_g * hp + bp;
                st.aa_s2[stage][ch] = aa_g * bp + lp;
                out = lp;
            }
        }

        return out;
    }

} // namespace TptFilter_AnalogEmulation