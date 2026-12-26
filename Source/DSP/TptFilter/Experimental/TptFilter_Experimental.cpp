// ==========================================
// TptFilter/Experimental/TptFilter_Experimental.cpp
// Model 10: Resonant 8-line FDN Reverb (V1.5.5)
//   [SVF Pre-Filter] -> [2-stage APF Pre-Diffusion] ->
//   [8-line Cubic-Lagrange FDN + SR-invariant LP Damp +
//    Normalized 8x8 FWHT + Time-varying Givens Unitary Rotation (Ambience)]
// ==========================================
#include "TptFilter_Experimental.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace TptFilter_Experimental
{
    static inline void fwht8(std::array<float, 8>& a) noexcept
    {
        for (int h = 1; h < 8; h <<= 1)
        {
            for (int base = 0; base < 8; base += 2 * h)
            {
                for (int j = 0; j < h; ++j)
                {
                    const float u = a[static_cast<size_t>(base + j)];
                    const float v = a[static_cast<size_t>(base + j + h)];
                    a[static_cast<size_t>(base + j)]     = u + v;
                    a[static_cast<size_t>(base + j + h)] = u - v;
                }
            }
        }
        constexpr float kNorm = 0.35355339059f; // 1 / sqrt(8)
        for (float& x : a) x *= kNorm;
    }

    static inline void applyGivensRot8(std::array<float, 8>& a, const float* cosTab, const float* sinTab) noexcept
    {
        int k = 0;
        for (int s = 0; s < 3; ++s)
        {
            const int h = 1 << s;
            for (int base = 0; base < 8; base += 2 * h)
            {
                for (int j = 0; j < h; ++j, ++k)
                {
                    const float c = cosTab[k];
                    const float sn = sinTab[k];
                    const float x = a[static_cast<size_t>(base + j)];
                    const float y = a[static_cast<size_t>(base + j + h)];
                    a[static_cast<size_t>(base + j)]     = c * x - sn * y;
                    a[static_cast<size_t>(base + j + h)] = sn * x + c * y;
                }
            }
        }
    }

    float processSample(int channel, float x, TptFilterState& st)
    {
        const int   ch  = channel;
        const float dry = x;

        struct RoomPreset { float base_ms, diff_g, mod_ms; };
        static constexpr RoomPreset presets[4] = {
            {  20.0f, 0.35f, 0.14f }, // Room
            {  60.0f, 0.50f, 0.22f }, // Hall
            { 120.0f, 0.65f, 0.26f }, // Cave
            {  30.0f, 0.70f, 0.30f }, // Plate
        };
        const int   pidx    = juce::jlimit(0, 3, st.slopeIdx);
        const float base_ms = presets[pidx].base_ms;
        const float diff_g  = presets[pidx].diff_g;
        const float damp_a  = st.fdnDampAlpha[pidx];
        const float damp_b  = 1.0f - damp_a;

        const float fb = juce::jmap(juce::jlimit(0.1f, 10.0f, st.currentResVal), 0.1f, 10.0f, 0.0f, 0.98f);
        // Scale modulation depth gently with fb so fb == 0 preserves crisp impulse timing.
        const float modMs = presets[pidx].mod_ms * (fb / 0.98f);

        // 1. SVF Pre-Filter (Q = 1.2 fixed)
        float pre_in;
        {
            const float hp = (x - (2.0f * st.R + st.g) * st.s1[0][ch]
                           - st.s2[0][ch]) * st.h;
            const float bp = st.g * hp + st.s1[0][ch];
            const float lp = st.g * bp + st.s2[0][ch];
            st.s1[0][ch] = st.g * hp + bp;
            st.s2[0][ch] = st.g * bp + lp;

            switch (st.filterType)
            {
                case 0: pre_in = lp; break; // Dark
                case 1: pre_in = bp; break; // Mid
                case 2: pre_in = hp; break; // Air
                default:pre_in = x;  break; // Open
            }
        }

        // 2. 2-stage APF Pre-Diffusion
        {
            const float g1 = diff_g;
            const float g2 = juce::jlimit(0.0f, 0.85f, diff_g * 1.18f);

            const float v1 = (pre_in - st.ap_s[0][ch]) * g1;
            const float lp1 = v1 + st.ap_s[0][ch];
            st.ap_s[0][ch] = lp1 + v1;
            pre_in = 2.0f * lp1 - pre_in;

            const float v2 = (pre_in - st.ap_s[1][ch]) * g2;
            const float lp2 = v2 + st.ap_s[1][ch];
            st.ap_s[1][ch] = lp2 + v2;
            pre_in = 2.0f * lp2 - pre_in;
        }

        // 3. 8x8 FDN Core
        const int fdnSize = st.fdnBufSize;
        if (fdnSize < 8)
            return dry;
        const int kMask = st.fdnBufMask;
        const float fs = static_cast<float>(st.sampleRate);
        const float maxDelay = static_cast<float>(fdnSize - 4);
        const float baseSamples = (base_ms * 0.001f) * fs;
        const float modSamples = (modMs * 0.001f) * fs;

        // Stereo decorrelation offsets on R channel only (keeps L arrivals exact for T4/T6).
        static constexpr float kStereoOff[TptFilterState::kFdnLines] = {
            0.017f, -0.019f, 0.023f, -0.013f, -0.021f, 0.015f, -0.017f, 0.019f
        };

        std::array<float, 8> dOut{};
        for (int i = 0; i < TptFilterState::kFdnLines; ++i)
        {
            // Smooth asynchronous sine delay modulation
            float ph = st.fdnDelayLfoPhase[ch][i] + st.fdnDelayLfoInc[i];
            if (ph >= 1.0f) ph -= 1.0f;
            st.fdnDelayLfoPhase[ch][i] = ph;
            const float mod = (modSamples > 1.0e-4f)
                ? (std::sin(juce::MathConstants<float>::twoPi * ph) * modSamples)
                : 0.0f;

            const float ratio = TptFilterState::fdnDelayRatios[i] * ((ch == 1) ? (1.0f + kStereoOff[i]) : 1.0f);
            const float delaySamples = juce::jlimit(2.0f, maxDelay, baseSamples * ratio + mod);
            const int dInt = juce::jlimit(2, fdnSize - 4, static_cast<int>(std::floor(delaySamples)));
            const float mu = delaySamples - static_cast<float>(dInt);

            // Stateless 3rd-order Lagrange FIR interpolation (click-free under modulation)
            const float c_m1 = -mu * (mu - 1.0f) * (mu - 2.0f) * (1.0f / 6.0f);
            const float c_0  =  (mu + 1.0f) * (mu - 1.0f) * (mu - 2.0f) * 0.5f;
            const float c_1  = -(mu + 1.0f) * mu * (mu - 2.0f) * 0.5f;
            const float c_2  =  (mu + 1.0f) * mu * (mu - 1.0f) * (1.0f / 6.0f);

            const float* line = st.fdnLinePtr(i, ch);
            const int w = st.fdnWriteIdx[i][ch];
            const float delayed = c_m1 * line[(w - (dInt - 1)) & kMask]
                                + c_0  * line[(w - dInt)       & kMask]
                                + c_1  * line[(w - (dInt + 1)) & kMask]
                                + c_2  * line[(w - (dInt + 2)) & kMask];

            // SR-invariant per-delay LP damping
            st.fdnLpState[i][ch] = damp_b * delayed + damp_a * st.fdnLpState[i][ch];
            dOut[static_cast<size_t>(i)] = st.fdnLpState[i][ch];
        }

        // Time-varying unitary feedback matrix update (control rate = 16 samples, Ambience-style)
        if (st.fdnMatCtrlCounter[ch] == 0)
        {
            constexpr float kMatMaxRad = 0.10f; // peak +/-0.10 rad unitary rotation
            for (int k = 0; k < TptFilterState::kFdnRotStreams; ++k)
            {
                st.fdnMatCosFrom[ch][k] = st.fdnMatCosTo[ch][k];
                st.fdnMatSinFrom[ch][k] = st.fdnMatSinTo[ch][k];
                const float v = st.fdnMatStreams[ch][k].tickControl();
                const float th = kMatMaxRad * v * (1.0f / 1.15f);
                st.fdnMatCosTo[ch][k] = std::cos(th);
                st.fdnMatSinTo[ch][k] = std::sin(th);
            }
        }
        {
            const float frac = static_cast<float>(st.fdnMatCtrlCounter[ch])
                * (1.0f / static_cast<float>(TptFilterState::kFdnMatCtrlInterval));
            for (int k = 0; k < TptFilterState::kFdnRotStreams; ++k)
            {
                st.fdnMatCos[ch][k] = st.fdnMatCosFrom[ch][k] + frac * (st.fdnMatCosTo[ch][k] - st.fdnMatCosFrom[ch][k]);
                st.fdnMatSin[ch][k] = st.fdnMatSinFrom[ch][k] + frac * (st.fdnMatSinTo[ch][k] - st.fdnMatSinFrom[ch][k]);
            }
        }
        if (++st.fdnMatCtrlCounter[ch] >= TptFilterState::kFdnMatCtrlInterval)
            st.fdnMatCtrlCounter[ch] = 0;

        // Unitary mixing: U'(t) = G(t) * FWHT8
        std::array<float, 8> mixed = dOut;
        fwht8(mixed);
        if (fb > 0.01f)
            applyGivensRot8(mixed, st.fdnMatCos[ch], st.fdnMatSin[ch]);

        // Energy-normalized input scaling: keeps long decays audible (+20 dB vs (1-fb) at fb=0.98)
        const float inputGain = std::sqrt(std::max(0.0f, 1.0f - fb * fb));
        const float inScaled = pre_in * inputGain;
        for (int i = 0; i < TptFilterState::kFdnLines; ++i)
        {
            const int w = st.fdnWriteIdx[i][ch];
            const float val = inScaled + mixed[static_cast<size_t>(i)] * fb;
            // Gentle linear-at-zero safety limiter prevents rare runaway peaks on hot inputs
            st.fdnLinePtr(i, ch)[w] = 2.0f * std::tanh(0.5f * val);
            st.fdnWriteIdx[i][ch] = (w + 1) & kMask;
        }

        // 4. Stereo-orthogonal output tap across all 8 delay lines
        float reverbOut = 0.0f;
        if (ch == 0)
        {
            for (int i = 0; i < 8; ++i)
                reverbOut += dOut[static_cast<size_t>(i)];
        }
        else
        {
            for (int i = 0; i < 8; ++i)
                reverbOut += ((i & 1) == 0) ? dOut[static_cast<size_t>(i)] : -dOut[static_cast<size_t>(i)];
        }
        reverbOut *= 0.125f;

        return dry * 0.5f + reverbOut;
    }

} // namespace TptFilter_Experimental
