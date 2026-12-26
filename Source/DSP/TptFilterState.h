// ==========================================
// TptFilterState.h
// TptFilter の全 DSP 状態変数
// カテゴリファイルから共有されるデータ構造
// ==========================================
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cstdint>
#include <vector>

// BiquadCoeffs: DigitalPrecision / Z-Plane で使用
struct BiquadCoeffs
{
    float g     = 0.0f;
    float R     = 0.0f;
    float h     = 0.0f;
    // Elliptic 伝達零点ブレンド係数: alpha = gp / gz (零点周波数から逆算)
    // LP出力: lp + alpha² * hp → 零点 fz = fp/alpha で完全ノッチ
    // 非Ellipticモデルは 1.0f（効果なし）
    float alpha = 1.0f;
    // Model 17 (Butterworth V1.5.7) Vicanek-TPT matched LP correction
    float nyqMatch = 0.0f;
};

// Exact -3 dB normalized Bessel-Thomson poles (ascending Q order) for orders 2/4/8/16.
// Shared between TptFilter_DigitalPrecision and FilterVisualizer (single source of truth).
struct BesselTable
{
    static constexpr float w2[1] = { 1.272020f };
    static constexpr float q2[1] = { 0.577350f };

    static constexpr float w4[2] = { 1.430172f, 1.603358f };
    static constexpr float q4[2] = { 0.521935f, 0.805538f };

    static constexpr float w8[4] = { 1.778466f, 1.832093f, 1.953196f, 2.188726f };
    static constexpr float q8[4] = { 0.505991f, 0.559609f, 0.710852f, 1.225669f };

    static constexpr float w16[8] = {
        2.375823f, 2.394277f, 2.432277f, 2.492255f,
        2.578629f, 2.699350f, 2.870161f, 3.131492f
    };
    static constexpr float q16[8] = {
        0.501578f, 0.514571f, 0.542678f, 0.591145f,
        0.671382f, 0.810410f, 1.089064f, 1.929272f
    };

    static inline void get(int order, int k, float& outW, float& outQ) noexcept
    {
        if (order <= 2)       { outW = w2[0];  outQ = q2[0]; }
        else if (order <= 4)  { outW = w4[k];  outQ = q4[k]; }
        else if (order <= 8)  { outW = w8[k];  outQ = q8[k]; }
        else                  { outW = w16[k]; outQ = q16[k]; }
    }
};

struct TptFilterState
{
    // ===== コンテキスト (TptFilter が dispatch 前に設定) =====
    double sampleRate = 44100.0;
    int    filterModel = 0;
    int    filterType = 0;
    int    slopeIdx = 0;
    int    currentStages = 1;
    int    filterOrder = 2;
    float  smoothedDigitalCutoff = 1000.0f;
    float  scalerSVF = 1.0f;
    float  scalerMoog = 1.0f;

    // 係数計算用キャッシュ (updateCoefficients / processSample で更新)
    float  currentCutoffVal = 1000.0f;
    float  currentResVal = 0.707f;

    // ===== 共通係数 =====
    float g = 0.0f;
    float R = 0.0f;
    float h = 0.0f;
    float svfNyqMatch = 0.0f;  // Model 0 Vicanek-TPT matched LP correction
    float svfPrevG = 0.0f;     // Model 0 subblock g interpolation
    bool  svfHasPrevG = false;
    float ladderG = 0.0f;
    float ladderRes = 0.0f;

    // 決定論的サーマルノイズ生成器 (Model 1 / 2 自己発振シード)
    uint32_t noiseRng[2] = { 0x13579BDFu, 0x2468ACE1u };

    // ===== SVF 状態変数 =====
    float s1[8][2] = {};
    float s2[8][2] = {};

    // ===== Ladder 状態変数 =====
    float zdfState[8][2][4] = {};

    // ===== Bitcrush / SRR =====
    float srrPhase[2] = {};
    float srrHeld[2] = {};
    float srrPrevHeld[2] = {};
    // srrBitSteps: std::pow(2, bits) を updateCoefficients() で事前計算してキャッシュ。
    // processSample() 内で std::pow を呼ばないためのリアルタイム安全対策。
    float srrBitSteps = 65536.0f;  // デフォルト = 2^16 (16bit)

    // ===== Formant (Vowel) - 4-band Peterson & Barney / Klatt =====
    struct FormantTable
    {
        static constexpr float fHz[4][5] = {
            {  730.f,  270.f,  300.f,  530.f,  400.f }, // F1 (a, i, u, e, o)
            { 1090.f, 2290.f,  870.f, 1840.f,  840.f }, // F2
            { 2440.f, 3010.f, 2240.f, 2480.f, 2800.f }, // F3
            { 3400.f, 3700.f, 3300.f, 3500.f, 3400.f }  // F4 (singer's / presence)
        };
        static constexpr float bwHz[4][5] = {
            {  80.f,  60.f,  65.f,  70.f,  70.f }, // BW1
            { 110.f,  95.f,  90.f, 100.f,  90.f }, // BW2
            { 160.f, 150.f, 130.f, 140.f, 135.f }, // BW3
            { 240.f, 230.f, 210.f, 220.f, 220.f }  // BW4
        };
        // Type -> Vocal Tract Length scaling (type=1 is Male/Std for preset compatibility)
        static constexpr float vtlScale[4] = { 1.18f, 1.00f, 1.38f, 0.72f };
        // Phase-coherent alternating band gains
        static constexpr float gains[4] = { 1.0f, -0.55f, 0.25f, -0.15f };
    };

    float form_g[4] = {};
    float form_R[4] = {};
    float form_h[4] = {};
    float form_s1[4][2] = {};
    float form_s2[4][2] = {};

    // ===== Comb Filter / Waveguide Mesh 共用遅延ライン =====
    static constexpr int kCombBufSize = 16384;
    static constexpr int kCombBufMask = kCombBufSize - 1;

    float combBuffer[8][2][kCombBufSize] = {};
    int   combWriteIdx[8][2] = {};
    // Model 6 (Comb V1.5.4): per-sample delay smoothing + per-stage damping LP
    float combDelaySmoothed[2] = {};
    float combDampState[8][2] = {};
    float combDelayCoef = 0.005f;
    float combDampWarmAlpha = 0.5f;
    float combDampMetalAlpha = 0.2f;

    // ===== MS-20 SK Filter =====
    float sk_s1[8][2] = {};
    float sk_s2[8][2] = {};
    // MS-20 DCブロッカー: 実機のフィードバック経路コンデンサを模倣。
    // 非対称 tanh が生む DC 成分を各段で遮断し、動作点のドリフトを防ぐ。
    float ms20_dc_x1[8][2] = {};  // 1サンプル前のフィードバック入力
    float ms20_dc_y1[8][2] = {};  // 1サンプル前の DC ブロッカー出力
    // ms20DcAlpha: DC ブロッカーの極位置。
    // TptFilter::updateRateDependentCoeffs() が実効 SR から算出する。
    // 旧実装は 0.9995f 固定だったため、実効カットオフが SR に比例して動いていた
    // （44.1kHz で 3.5Hz → 192kHz では約 15Hz まで上昇し低域が痩せる）。
    // alpha = exp(-2π·fc/SR) で fc = 3.5Hz を SR によらず一定に保つ。
    float ms20DcAlpha = 0.9995f;  // デフォルト = 44.1kHz 相当

    // ===== All-Pass Phaser (Model 8 V1.5.4: closed-form ZDF + precomputed coeffs) =====
    float ap_s[16][2] = {};
    float ap_G[2][16] = {};
    float ap_inv[2][16] = {};

    // ===== Kilo All-Pass (Model 11 V1.5.5: Disperser smoothing) =====
    float kilo_g[16] = {};
    float kilo_target_g[16] = {};
    float kilo_R[16] = {};
    float kilo_s1[16][2] = {};
    float kilo_s2[16][2] = {};
    float kiloSmoothCoef = 0.01f;
    bool  kiloHasPrevG = false;

    // ===== Digital Precision =====
    std::array<BiquadCoeffs, 8> dpCoeffs{};
    float dp_s1[8][2] = {};
    float dp_s2[8][2] = {};

    // ===== Vactrol LPG (Model 21 V1.5.9: Buchla 292 nonlinear CdS decay) =====
    float lpgEnv[2] = {};
    float lpgTargetEnv = 0.5f;
    float lpgAttackCoef = 0.01f;
    float lpgReleaseCoef = 0.001f;
    float lpgTailReleaseCoef = 0.0003f;

    // ===== Modal Resonator (Model 22 V1.5.9: Nyquist fade + unity BP) =====
    static constexpr int numModalBands = 8;
    float modal_g[numModalBands] = {};
    float modal_R[numModalBands] = {};
    float modal_h[numModalBands] = {};
    float modal_gain[numModalBands] = {};
    float modal_s1[numModalBands][2] = {};
    float modal_s2[numModalBands][2] = {};

    // ===== Waveguide Mesh (Model 23) =====
    // 【V1.1.0 削除】wgBuffer / wgWriteIdx / wg_ap_state
    //   Model 23 の実装は combBuffer / combWriteIdx / comb_ap_state を流用しており、
    //   これらの専用メンバは宣言と reset() でのクリアだけで DSP から一切参照されて
    //   いなかった。1 インスタンス当たり 128KB（4 フィルターで 512KB）の死にメモリと
    //   起動毎の無駄なクリアループを削減するため削除。

    // ===== Bode Frequency Shifter (Niemitalo 2nd-order halfband allpass pair) =====
    // a^2 values for H(z) = (a^2 - z^-2) / (1 - a^2 z^-2), with 1-sample delay on chain A.
    float hilbertCoeffsA[4] = { 0.4794008656f, 0.8762184935f, 0.9765975895f, 0.9974992559f };
    float hilbertCoeffsB[4] = { 0.1617584983f, 0.7330289323f, 0.9453497003f, 0.9905991567f };
    float hilbertAx1[4][2] = {};
    float hilbertAx2[4][2] = {};
    float hilbertAy1[4][2] = {};
    float hilbertAy2[4][2] = {};
    float hilbertBx1[4][2] = {};
    float hilbertBx2[4][2] = {};
    float hilbertBy1[4][2] = {};
    float hilbertBy2[4][2] = {};
    float hilbertDelayA[2] = {};
    float bodePhase[2] = {};
    // 真のフィードバックループ用: 前サンプルのシフト出力を保持
    // FB増加でシフトが累積し Shepard Tone 的金属質サウンドを生む
    float bodeOutPrev[2] = {};
    float bodeShiftHz = 0.0f;
    float bodePhaseInc = 0.0f;
    float bodeDcX1[2] = {};
    float bodeDcY1[2] = {};

    // ===== Z-Plane 2D Morph (Model 25 V1.6.0: 4 maps + log-domain interp) =====
    struct ZPlaneMaps
    {
        static constexpr float fA[4][7] = {
            { 730, 1090, 2440, 4000, 6000, 8000, 10000 }, // 0: Vocal
            { 280,  620, 1250, 2200, 3600, 5600,  8400 }, // 1: Brass
            { 500, 1400, 2900, 4800, 7600,11000, 14800 }, // 2: Glass
            {  65,  140,  320, 1800, 5200, 9600, 15200 }  // 3: Sub-Air
        };
        static constexpr float qA[4][7] = {
            { 4.0f, 4.0f, 3.0f, 1.0f, 1.0f, 1.0f, 1.0f },
            { 2.8f, 3.5f, 3.2f, 2.5f, 1.8f, 1.2f, 0.9f },
            { 2.2f, 4.5f, 5.2f, 4.8f, 4.0f, 3.2f, 2.4f },
            { 3.8f, 2.6f, 1.4f, 0.8f, 2.2f, 3.2f, 3.6f }
        };
        static constexpr float fB[4][7] = {
            { 200,  500, 1200, 2800, 5000, 8500, 12000 },
            { 180,  420,  900, 1650, 2900, 4900,  9000 },
            { 360,  950, 2100, 3900, 6800,10400, 16000 },
            {  90,  220,  600, 2600, 6800,11800, 16500 }
        };
        static constexpr float qB[4][7] = {
            { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f },
            { 1.0f, 1.2f, 1.1f, 0.9f, 0.8f, 0.7f, 0.7f },
            { 1.2f, 2.5f, 3.2f, 3.5f, 3.8f, 4.0f, 3.5f },
            { 1.2f, 0.9f, 0.7f, 0.6f, 1.2f, 1.8f, 2.2f }
        };
        static constexpr float fC[4][7] = {
            { 300,  870, 2240, 4000, 6000, 8000, 10000 },
            { 420,  980, 1780, 3100, 5100, 7800, 12000 },
            { 720, 1950, 3500, 5900, 8900,12800, 16800 },
            {  55,  110,  240, 1100, 4100, 8200, 13800 }
        };
        static constexpr float qC[4][7] = {
            { 5.0f, 4.0f, 2.0f, 1.0f, 1.0f, 1.0f, 1.0f },
            { 3.8f, 4.6f, 4.2f, 3.0f, 2.2f, 1.5f, 1.0f },
            { 3.4f, 5.5f, 6.2f, 5.8f, 5.0f, 4.0f, 3.0f },
            { 5.0f, 3.6f, 2.0f, 1.0f, 2.8f, 4.2f, 4.8f }
        };
        static constexpr float fD[4][7] = {
            {  80,  120,  200, 4000, 8000,12000, 16000 },
            { 130,  310,  760, 1500, 3200, 6400, 11500 },
            { 280,  820, 1750, 3300, 6100, 9900, 15400 },
            { 110,  260,  740, 3400, 7900,12600, 17200 }
        };
        static constexpr float qD[4][7] = {
            { 3.0f, 2.0f, 1.0f, 1.0f, 2.0f, 3.0f, 4.0f },
            { 2.0f, 2.4f, 2.0f, 1.6f, 1.4f, 1.2f, 1.0f },
            { 1.8f, 3.2f, 4.0f, 4.2f, 4.5f, 3.8f, 3.0f },
            { 2.4f, 1.8f, 1.2f, 0.9f, 2.6f, 3.8f, 4.6f }
        };
    };

    std::array<BiquadCoeffs, 7> zplaneCoeffs{};
    float zp_target_g[7] = {};
    float zplane_s1[7][2] = {};
    float zplane_s2[7][2] = {};
    float zp_fc[7] = {};
    float zp_q[7] = {};
    bool  zpHasPrevG = false;

    // ===== Phased Array =====
    // Model 26: Slope 最大 16 段 (slopeIdx=3) に対応するため 16 段分確保。
    float pa_s[16][2] = {};

    // ===== Nyquist Anti-alias (Model 27 V1.6.1: precomputed Butterworth + Clean/Warm/Bright) =====
    // Slope=0->2, 1->4, 2->6, 3->8 stages (24/48/72/96 dB/oct)
    float aa_g = 0.0f;
    float aa_R[8] = {};
    float aa_h[8] = {};
    float aa_s1[8][2] = {};
    float aa_s2[8][2] = {};

    // ===== FDN Reverb (Model 10 V1.5.5: 8-line FWHT + Givens time-varying matrix) =====
    // Inspired by Ambience's MatModStream + Kronecker Givens butterfly (Schlecht & Habets).
    static constexpr int kFdnLines = 8;
    static constexpr int kFdnRotStreams = 12; // 3 stages (stride 1/2/4) x 4 pairs
    static constexpr int kFdnMatCtrlInterval = 16;
    static constexpr int kMinFdnBufSize = 16384;
    static constexpr float kFdnMaxDelaySec = 0.120f * 1.98f;
    static constexpr float fdnDelayRatios[kFdnLines] = {
        1.0f, 1.313f, 1.637f, 1.911f, 1.073f, 1.229f, 1.471f, 1.777f
    };

    struct FdnModStream
    {
        uint32_t rngState = 1u;
        float lp1 = 0.0f;
        float lp2 = 0.0f;
        float coeff = 0.01f;
        float gain = 1.0f;

        float tickControl() noexcept
        {
            rngState ^= rngState << 13;
            rngState ^= rngState >> 17;
            rngState ^= rngState << 5;
            const float u = static_cast<float>(static_cast<int32_t>(rngState)) * (1.0f / 2147483648.0f);
            lp1 += coeff * (u - lp1);
            lp2 += coeff * (lp1 - lp2);
            const float x = gain * lp2 * (1.0f / 1.15f);
            return 1.15f * x / std::sqrt(1.0f + x * x);
        }
    };

    std::vector<float> fdnBuffer;
    int   fdnBufSize = 0;
    int   fdnBufMask = 0;
    int   fdnWriteIdx[kFdnLines][2] = {};
    float fdnLpState[kFdnLines][2] = {};
    float fdnDampAlpha[4] = { 0.35f, 0.55f, 0.78f, 0.18f }; // SR-invariant (Room/Hall/Cave/Plate)
    FdnModStream fdnMatStreams[2][kFdnRotStreams];
    float fdnMatCosFrom[2][kFdnRotStreams] = {};
    float fdnMatCosTo[2][kFdnRotStreams]   = {};
    float fdnMatSinFrom[2][kFdnRotStreams] = {};
    float fdnMatSinTo[2][kFdnRotStreams]   = {};
    float fdnMatCos[2][kFdnRotStreams]     = {};
    float fdnMatSin[2][kFdnRotStreams]     = {};
    int   fdnMatCtrlCounter[2] = {};
    float fdnDelayLfoPhase[2][kFdnLines] = {};
    float fdnDelayLfoInc[kFdnLines] = {};

    float* fdnLinePtr(int line, int ch) noexcept
    {
        return fdnBuffer.data() + static_cast<size_t>((line * 2 + ch) * fdnBufSize);
    }

    const float* fdnLinePtr(int line, int ch) const noexcept
    {
        return fdnBuffer.data() + static_cast<size_t>((line * 2 + ch) * fdnBufSize);
    }

    // ===== TB-303 Coupled Diode Ladder (18nF/33nF + 160Hz FB HPF) =====
    float diode_g1 = 0.0f;       // Stage 1 integrator gain (33/18 * g_base)
    float diode_g = 0.0f;        // Stages 2-4 integrator gain (g_base)
    float diode_ghpf = 0.0f;     // ~160 Hz feedback-path HPF (C20/R47)
    float diode_h = 0.0f;        // 8 Hz output DC blocker HPF
    float diodeFbHpfS[2] = {};   // 160 Hz feedback HPF state
    float diodeHpfS[2] = {};     // 8 Hz output HPF state
    // Precomputed Thomas forward-elimination factors for coupled 4-stage ladder
    float diodeM[3] = {};
    float diodeDp[4] = {};
    float diodeYu[4] = {};       // Open-loop response to unit input u=1

    // ===== AGC =====
    float rmsIn[2] = {};
    float rmsOut[2] = {};
    float agcGain[2] = { 1.0f, 1.0f };

    // ===== AGC SR 依存係数 =====
    // TptFilter::updateRateDependentCoeffs() で計算、processSample() で使用。
    // 固定係数 0.005/0.0005 は SR によってタイムコンスタントが変わるため
    // SR から exp(-1/(τ·SR)) で計算し SR 非依存の時定数を保証する。
    // 【V1.1.0 修正】processSample() はオーバーサンプリング有効時に OS 後の
    // レートで走るため、prepare() 時のホスト SR ではなく「実効レート」で
    // 計算する必要がある（旧実装では OS 時に時定数が 2〜16 倍速くなっていた）。
    // rmsCoef  : τ ≈ 4.5 ms  (RMS 追従速度)
    // agcCoef  : τ ≈ 45 ms   (AGC ゲイン平滑速度)
    float rmsCoef = 0.005f;    // デフォルト = 44.1kHz 相当
    float agcCoef = 0.0005f;   // デフォルト = 44.1kHz 相当

    // ===== Wavefolder 2nd-order ADAA (Model 9 V1.5.5) =====
    // f(x) = sin(x + b) - sin(b), F1(x) = -cos(x + b) - sin(b)*x, F2(x) = -sin(x + b) - 0.5*sin(b)*x^2
    // Double precision prevents difference-quotient cancellation noise.
    double wf_x_z1[8][2] = {};
    double wf_x_z2[8][2] = {};
    double wf_g_z1[8][2] = {};
};