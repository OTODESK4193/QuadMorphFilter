// ==========================================
// TptFilter/DigitalPrecision/TptFilter_DigitalPrecision.cpp
// Model 17,18,19,20
// ==========================================
#include "TptFilter_DigitalPrecision.h"
#include <cmath>
#include <algorithm>

namespace TptFilter_DigitalPrecision
{

    void updateCoeffs(TptFilterState& st)
    {
        const float fc  = st.smoothedDigitalCutoff;
        const float res = juce::jlimit(0.1f, 10.0f, st.currentResVal);
        const float sr  = static_cast<float>(st.sampleRate);
        const float maxSafeFreq = sr * 0.45f;
        const float pi  = juce::MathConstants<float>::pi;

        const float rippleDb = juce::jmap(res, 0.1f, 10.0f, 0.1f, 3.0f);
        const float eps      = std::sqrt(std::pow(10.0f, rippleDb / 10.0f) - 1.0f);
        const float xiEll    = juce::jmap(res, 0.1f, 10.0f, 0.35f, 0.90f);
        const int   stages   = juce::jlimit(1, static_cast<int>(st.dpCoeffs.size()), st.currentStages);
        const int   order    = juce::jmax(2, st.filterOrder);
        const int   m        = st.filterModel;

        for (int k = 0; k < stages; ++k)
        {
            // Ascending Q ordering (pIdx = stages-1..0): lowest-Q first prevents internal peaks
            const int pIdx = (stages - 1) - k;
            const float theta = pi * (2.0f * static_cast<float>(pIdx) + 1.0f) / (2.0f * static_cast<float>(order));

            float q         = 0.707f;
            float freqScale = 1.0f;

            if (m == 17)
            {
                // Butterworth (V1.5.7): gentle musical qBoost (1.0..2.2) with safe cap at Q=12
                const float qButter = 1.0f / (2.0f * std::sin(theta));
                const float qBoost  = juce::jmap(res, 0.1f, 10.0f, 1.0f, 2.2f);
                q = std::clamp(qButter * qBoost, 0.5f, 12.0f);
            }
            else if (m == 18)
            {
                // Chebyshev Type I (V1.5.8): ascending Q + safe cap Q <= 18
                const float a      = (1.0f / static_cast<float>(order)) * std::asinh(1.0f / eps);
                const float real_p = -std::sinh(a) * std::sin(theta);
                const float imag_p =  std::cosh(a) * std::cos(theta);
                const float wn2    = real_p * real_p + imag_p * imag_p;
                freqScale          = std::sqrt(wn2);
                q                  = std::clamp(freqScale / (-2.0f * real_p), 0.5f, 18.0f);
            }
            else if (m == 19)
            {
                // Bessel-Thomson (V1.5.8): exact -3 dB normalized poles morphed toward Butterworth
                float bw = 1.0f, bq = 0.577350f;
                BesselTable::get(order, k, bw, bq);
                const float qButter = 1.0f / (2.0f * std::sin(theta));
                const float morph   = juce::jmap(res, 0.1f, 10.0f, 0.0f, 1.0f);
                freqScale = bw * (1.0f - morph) + morph;
                q         = std::clamp(bq * (1.0f - morph) + qButter * morph, 0.5f, 12.0f);
            }
            else if (m == 20)
            {
                // Elliptic / Cauer (V1.5.8): Chebyshev poles paired with distributed stopband zeros
                const float a      = (1.0f / static_cast<float>(order)) * std::asinh(1.0f / (eps * 0.5f));
                const float real_p = -std::sinh(a) * std::sin(theta);
                const float imag_p =  std::cosh(a) * std::cos(theta);
                const float wn2    = real_p * real_p + imag_p * imag_p;
                freqScale          = std::sqrt(wn2);
                q                  = std::clamp((freqScale / (-2.0f * real_p)) * 1.15f, 0.5f, 18.0f);
            }

            const float sectionFreq = std::clamp(fc * freqScale, 20.0f, maxSafeFreq);
            const float sectionWd   = pi * sectionFreq / sr;

            st.dpCoeffs[k].g = std::tan(sectionWd);
            const float baseR = 1.0f / (2.0f * q);
            if (m == 17 && st.filterType == 0)
            {
                // Vicanek-TPT matched LP correction eliminates BLT Nyquist cramping
                const float wNyq = (sr * 0.5f) / sectionFreq;
                const float d1 = 1.0f - wNyq * wNyq;
                const float d2 = wNyq / q;
                const float aNyq = 1.0f / std::sqrt(d1 * d1 + d2 * d2);
                st.dpCoeffs[k].nyqMatch = aNyq;
                st.dpCoeffs[k].R = baseR * (1.0f + aNyq);
            }
            else
            {
                st.dpCoeffs[k].nyqMatch = 0.0f;
                st.dpCoeffs[k].R = baseR;
            }
            st.dpCoeffs[k].h = 1.0f / (1.0f + 2.0f * st.dpCoeffs[k].R * st.dpCoeffs[k].g
                              + st.dpCoeffs[k].g * st.dpCoeffs[k].g);

            if (m == 20)
            {
                // Distributed Chebyshev/Cauer stopband zero paired closest-zero -> highest-Q pole
                const float cosTh = std::max(0.08f, std::cos(theta));
                if (st.filterType == 2) // HP: zero mirrored below fc (a = gz / gp < 1)
                {
                    const float fz = std::clamp(fc * xiEll * cosTh, 20.0f, maxSafeFreq);
                    const float gz = std::tan(pi * fz / sr);
                    st.dpCoeffs[k].alpha = gz / std::max(1.0e-6f, st.dpCoeffs[k].g);
                }
                else // LP: zero above fc (a = gp / gz < 1)
                {
                    const float fz = std::clamp(fc / (xiEll * cosTh), 20.0f, maxSafeFreq);
                    const float gz = std::tan(pi * fz / sr);
                    st.dpCoeffs[k].alpha = st.dpCoeffs[k].g / std::max(1.0e-6f, gz);
                }
            }
            else
            {
                st.dpCoeffs[k].alpha = 1.0f;
            }
        }
    }

    float processSample(int channel, float x, TptFilterState& st)
    {
        float out = x;
        const int ch = channel;

        for (int stage = 0; stage < st.currentStages; ++stage)
        {
            if (stage >= (int)st.dpCoeffs.size()) break;
            const float cur_g = st.dpCoeffs[stage].g;
            const float cur_R = st.dpCoeffs[stage].R;
            const float cur_h = st.dpCoeffs[stage].h;

            const float hp = (out - (2.0f * cur_R + cur_g) * st.dp_s1[stage][ch]
                - st.dp_s2[stage][ch]) * cur_h;
            const float bp = cur_g * hp + st.dp_s1[stage][ch];
            const float lp = cur_g * bp + st.dp_s2[stage][ch];
            st.dp_s1[stage][ch] = cur_g * hp + bp;
            st.dp_s2[stage][ch] = cur_g * bp + lp;

            if (st.filterModel == 20)
            {
                const float a  = st.dpCoeffs[stage].alpha;
                const float a2 = a * a;
                if      (st.filterType == 0) out = lp + a2 * hp;
                else if (st.filterType == 1) out = 2.0f * cur_R * bp; // Unity-peak BP
                else if (st.filterType == 2) out = hp + a2 * lp;
                else                         out = lp + hp;
            }
            else if (st.filterModel == 17)
            {
                if      (st.filterType == 0) out = lp - st.dpCoeffs[stage].nyqMatch * hp;
                else if (st.filterType == 1) out = 2.0f * cur_R * bp; // Unity-peak BP
                else if (st.filterType == 2) out = hp;
                else                         out = lp + hp;
            }
            else
            {
                if      (st.filterType == 0) out = lp;
                else if (st.filterType == 1) out = 2.0f * cur_R * bp; // Unity-peak BP (M18/19)
                else if (st.filterType == 2) out = hp;
                else                         out = lp + hp;
            }
        }

        return out;
    }

} // namespace TptFilter_DigitalPrecision