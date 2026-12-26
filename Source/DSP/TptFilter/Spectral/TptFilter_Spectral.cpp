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
                    st.kilo_h[k] = 1.0f / (1.0f + 2.0f * st.kilo_R[k] * tgtG + tgtG * tgtG);
                }
            }
            st.kiloHasPrevG = true;
        }
        // ----- Model 25: Z-Plane 2D Morph -----
        else if (st.filterModel == 25)
        {
            float maxSafeFreq = (float)st.sampleRate * 0.45f;
            float xv = juce::jmap(std::log10(fc),
                std::log10(20.0f), std::log10(20000.0f), 0.0f, 1.0f);
            float yv = juce::jmap(res, 0.1f, 10.0f, 0.0f, 1.0f);
            xv = std::clamp(xv, 0.0f, 1.0f);
            yv = std::clamp(yv, 0.0f, 1.0f);

            const float fA[7] = { 730,1090,2440,4000,6000, 8000,10000 };
            const float qA[7] = { 4,4,3,1,1,1,1 };
            const float fB[7] = { 200, 500,1200,2800,5000, 8500,12000 };
            const float qB[7] = { .5f,.5f,.5f,.5f,.5f,.5f,.5f };
            const float fC[7] = { 300, 870,2240,4000,6000, 8000,10000 };
            const float qC[7] = { 5,4,2,1,1,1,1 };
            const float fD[7] = { 80, 120, 200,4000,8000,12000,16000 };
            const float qD[7] = { 3,2,1,1,2,3,4 };

            static_assert(std::tuple_size_v<decltype(st.zplaneCoeffs)> >= 7,
                          "zplaneCoeffs must hold at least 7 sections");

            for (int k = 0; k < 7; ++k)
            {
                float interpFc = fA[k] * (1 - xv) * (1 - yv) + fB[k] * xv * (1 - yv)
                    + fC[k] * (1 - xv) * yv + fD[k] * xv * yv;
                float interpQ = qA[k] * (1 - xv) * (1 - yv) + qB[k] * xv * (1 - yv)
                    + qC[k] * (1 - xv) * yv + qD[k] * xv * yv;

                st.zp_fc[k] = std::clamp(interpFc, 20.0f, maxSafeFreq);
                st.zp_q[k] = std::max(0.5f, interpQ);

                float wd = juce::MathConstants<float>::pi * st.zp_fc[k] / (float)st.sampleRate;
                st.zplaneCoeffs[k].g = std::tan(wd);
                st.zplaneCoeffs[k].R = 1.0f / (2.0f * st.zp_q[k]);
                st.zplaneCoeffs[k].h = 1.0f / (1.0f + 2.0f * st.zplaneCoeffs[k].R
                    * st.zplaneCoeffs[k].g
                    + st.zplaneCoeffs[k].g * st.zplaneCoeffs[k].g);
            }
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
            st.ap_out_prev[ch] = sig;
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
                st.kilo_h[stage] = cur_h;

                const float hp = (out - (2.0f * cur_R + cur_g) * st.kilo_s1[stage][ch]
                    - st.kilo_s2[stage][ch]) * cur_h;
                const float bp = cur_g * hp + st.kilo_s1[stage][ch];
                const float lp = cur_g * bp + st.kilo_s2[stage][ch];
                st.kilo_s1[stage][ch] = cur_g * hp + bp;
                st.kilo_s2[stage][ch] = cur_g * bp + lp;
                out = lp - 2.0f * cur_R * bp + hp;
            }
        }
        // ----- Model 24: Bode Frequency Shifter -----
        // アーキテクチャ: 4段 IIR APF ヒルベルト変換ペア + 正弦波乗算器 + フィードバックループ
        //
        // 真のフィードバック:
        //   入力 = ドライ + FB × 前サンプル出力
        //   → FB を増やすと出力が入力に戻り続け、シフトが累積
        //   → Shepard Tone 的な金属質・無限ループ感 (Bode 周波数シフターの真骨頂)
        //
        // Shift マッピング（対数中心対称）:
        //   Cutoff = sqrt(20 × 20000) ≈ 632Hz → 0Hz シフト (中立点)
        //   Cutoff = 20Hz    → −1000Hz シフト
        //   Cutoff = 20000Hz → +1000Hz シフト
        //   ノブを中央に置いたとき「ほぼシフトなし」になる直感的なマッピング
        //
        // Type 0 (Up):   上側帯域 (A·cos − B·sin) = 入力スペクトル全体を +shiftHz 上方移動
        // Type 1 (Down): 下側帯域 (A·cos + B·sin) = 入力スペクトル全体を −shiftHz 下方移動
        else if (m == 24)
        {
            // ── フィードバック入力（tanh で安定化）──
            const float fb  = juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.0f, 0.95f);
            const float fb_in = std::tanh(out + fb * st.bodeOutPrev[ch]);

            // ── ヒルベルト変換: Niemitalo 2次 IIR APF ペア + A系列 1サンプル遅延 ──
            // H_i(z) = (a_i^2 - z^-2) / (1 - a_i^2 z^-2)
            //   => y[n] = a_i^2 * (x[n] + y[n-2]) - x[n-2]
            // 1サンプル遅延 z^-1 を A 系列へ挿入し、全帯域で ~90° 位相差を確保する。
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

            // ── 対数中心対称 Shift マッピング ──
            const float logMin    = std::log10(20.0f);
            const float logMax    = std::log10(20000.0f);
            const float logCenter = (logMin + logMax) * 0.5f;   // ≈ log10(632)
            const float logCutoff = std::log10(
                juce::jlimit(20.0f, 20000.0f, st.smoothedDigitalCutoff));
            const float normalized = (logCutoff < logCenter)
                ? (logCutoff - logCenter) / (logCenter - logMin)   // -1 to 0
                : (logCutoff - logCenter) / (logMax - logCenter);  //  0 to +1
            const float shiftHz = normalized * 1000.0f;

            // ── 位相発振器 ──
            const float phaseInc = juce::MathConstants<float>::twoPi
                                   * shiftHz / (float)st.sampleRate;
            st.bodePhase[ch] += phaseInc;
            if (st.bodePhase[ch] > juce::MathConstants<float>::twoPi)
                st.bodePhase[ch] -= juce::MathConstants<float>::twoPi;
            if (st.bodePhase[ch] < 0.0f)
                st.bodePhase[ch] += juce::MathConstants<float>::twoPi;

            const float oscCos = std::cos(st.bodePhase[ch]);
            const float oscSin = std::sin(st.bodePhase[ch]);

            // ── 帯域選択 + フィードバック状態更新 ──
            // H_A / H_B ≈ -j (A が 90° 遅れ) のため:
            //   Up   (+shiftHz): A*cos + B*sin
            //   Down (-shiftHz): A*cos - B*sin
            const float shifted = (st.filterType == 0 || st.filterType == 2)
                ? (in_A * oscCos + in_B * oscSin)   // Up: 上側帯域 (+shiftHz)
                : (in_A * oscCos - in_B * oscSin);  // Down: 下側帯域 (-shiftHz)

            st.bodeOutPrev[ch] = shifted;  // 次サンプルのフィードバック用に保存
            out = shifted;                  // AGC がレベルを正規化
        }
        // ----- Model 25: 2D Morph (旧 Z-Plane) -----
        // Cutoff (X軸) × Res (Y軸) の 2次元空間で 4コーナープリセット間を双線形補間し、
        // 7段の SVF を駆動するモーフィングEQ。
        //
        // Type 別処理モード:
        //   LP (Type 0): 7段 LP 直列カスケード → 多バンド LP 傾斜 EQ
        //   BP (Type 1): 7段 BP 並列合計 / 7 → フォルマント共鳴バンク（リゾネーター）
        //   HP (Type 2): 7段 HP 直列カスケード → 多バンド HP 傾斜 EQ
        //   Notch (Type 3): 7段 Notch(LP+HP) 並列合計 / 7 → ハーモニックノッチバンク
        //
        // 並列合成モード (BP/Notch): 各段が元の信号を独立処理し出力を合計。
        //   → 「7バンドグラフィックEQ」的な効果（各段が異なる fc で特定帯域を処理）
        else if (m == 25)
        {
            if (st.filterType == 1)
            {
                // BP 並列合成: 7バンドリゾネーター
                const float original = out;
                float sum_bp = 0.0f;
                for (int stage = 0; stage < 7; ++stage)
                {
                    if (stage >= (int)st.zplaneCoeffs.size()) break;
                    const float cur_g = st.zplaneCoeffs[stage].g;
                    const float cur_R = st.zplaneCoeffs[stage].R;
                    const float cur_h = st.zplaneCoeffs[stage].h;
                    float hp = (original - (2.0f * cur_R + cur_g) * st.zplane_s1[stage][ch]
                        - st.zplane_s2[stage][ch]) * cur_h;
                    float bp = cur_g * hp + st.zplane_s1[stage][ch];
                    float lp = cur_g * bp + st.zplane_s2[stage][ch];
                    st.zplane_s1[stage][ch] = cur_g * hp + bp;
                    st.zplane_s2[stage][ch] = cur_g * bp + lp;
                    sum_bp += bp;
                }
                out = sum_bp / 7.0f;
            }
            else if (st.filterType == 3)
            {
                // Notch 並列合成: 7点ハーモニックノッチバンク
                const float original = out;
                float sum_notch = 0.0f;
                for (int stage = 0; stage < 7; ++stage)
                {
                    if (stage >= (int)st.zplaneCoeffs.size()) break;
                    const float cur_g = st.zplaneCoeffs[stage].g;
                    const float cur_R = st.zplaneCoeffs[stage].R;
                    const float cur_h = st.zplaneCoeffs[stage].h;
                    float hp = (original - (2.0f * cur_R + cur_g) * st.zplane_s1[stage][ch]
                        - st.zplane_s2[stage][ch]) * cur_h;
                    float bp = cur_g * hp + st.zplane_s1[stage][ch];
                    float lp = cur_g * bp + st.zplane_s2[stage][ch];
                    st.zplane_s1[stage][ch] = cur_g * hp + bp;
                    st.zplane_s2[stage][ch] = cur_g * bp + lp;
                    sum_notch += (lp + hp);  // Notch = LP + HP
                }
                out = sum_notch / 7.0f;
            }
            else
            {
                // LP (Type 0) / HP (Type 2): 直列カスケード
                for (int stage = 0; stage < 7; ++stage)
                {
                    if (stage >= (int)st.zplaneCoeffs.size()) break;
                    const float cur_g = st.zplaneCoeffs[stage].g;
                    const float cur_R = st.zplaneCoeffs[stage].R;
                    const float cur_h = st.zplaneCoeffs[stage].h;
                    float hp = (out - (2.0f * cur_R + cur_g) * st.zplane_s1[stage][ch]
                        - st.zplane_s2[stage][ch]) * cur_h;
                    float bp = cur_g * hp + st.zplane_s1[stage][ch];
                    float lp = cur_g * bp + st.zplane_s2[stage][ch];
                    st.zplane_s1[stage][ch] = cur_g * hp + bp;
                    st.zplane_s2[stage][ch] = cur_g * bp + lp;
                    if (st.filterType == 0) out = lp;
                    else                    out = hp;  // Type 2 = HP
                }
            }
        }
        // ----- Model 26: Phased Array -----
        // アーキテクチャ: 1次 APF × N 段を交互フィードバック (偶数段=+fb, 奇数段=-fb) で駆動し、
        //   各段の出力を後段優先の重み付きで加算する。
        //   Depth(Res) が増えるほど干渉が強まり複雑なコム状着色が生まれる。
        //
        // Type 0 (Blend): ドライ + mixedPhase (自然なブレンド)
        // Type 2 (Wet):   mixedPhase のみ (完全ウェット)
        //
        // 旧実装の出力 ×0.3f は常時 -10dB のオフセットをもたらし、
        // 他モデルとのモーフィング時に音量段差が生じていた。削除して AGC に委ねる。
        else if (m == 26)
        {
            // ループ外で fb 基準値を事前計算（16 段カスケード時の暴走を避けるため上限 0.55）。
            const float fbBase = juce::jmap(st.currentResVal, 0.1f, 10.0f, 0.0f, 0.55f);
            float mixedPhase = 0.0f;
            float in_ap = out;
            for (int stage = 0; stage < st.currentStages; ++stage)
            {
                const float fb = ((stage & 1) != 0) ? -fbBase : fbBase;
                const float ap_in = std::tanh(in_ap + fb * st.pa_out_prev[stage][ch]);
                const float v = (ap_in - st.pa_s[stage][ch]) * st.ladderG;
                const float lp = v + st.pa_s[stage][ch];
                st.pa_s[stage][ch] = lp + v;
                const float stage_out = 2.0f * lp - ap_in;
                st.pa_out_prev[stage][ch] = stage_out;
                mixedPhase += stage_out * ((float)(stage + 1) / (float)st.currentStages);
                in_ap = std::tanh(stage_out);
            }
            // Blend (Type 0): (ドライ + ウェット) × 0.5 → 穏やかな位相干渉（構成的）
            // Wet   (Type 2): ドライ − ウェット → 逆相ミックス → 位相キャンセルでコムノッチ発生
            //   APF は振幅フラット（|H|=1）なのでドライ+ウェットは差が少ないが、
            //   ドライ−ウェットは位相差分が振幅差として現れ明確なノッチが発生する
            if (st.filterType == 0)
                out = (out + mixedPhase) * 0.5f;
            else
                out = out - mixedPhase;
        }

        return out;
    }

} // namespace TptFilter_Spectral