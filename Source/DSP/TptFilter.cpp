// ==========================================
// TptFilter.cpp
// Dispatcher + 共通処理
// ==========================================
#include "TptFilter.h"
#include <cmath>
#include <algorithm>

// ==========================================
// Constructor
// ==========================================
TptFilter::TptFilter()
{
    targetCutoff = 1000.0f;
    targetRes = 0.707f;
    lastRes = 0.707f;
    state.smoothedDigitalCutoff = 1000.0f;
    state.currentCutoffVal = 1000.0f;
    state.currentResVal = 0.707f;
}

// ==========================================
// prepare
// ==========================================
void TptFilter::prepare(double newSampleRate, int samplesPerBlock, int numChannels)
{
    state.sampleRate = newSampleRate;
    maxChannels = juce::jmin(numChannels, 2);

    state.smoothedDigitalCutoff = targetCutoff;
    state.currentCutoffVal = targetCutoff;
    lastRes = targetRes;
    state.currentResVal = targetRes;

    // ===== FDN バッファの動的事前確保 (OS 4x 最大時・8ラインにも対応) =====
    // Cave (120ms) x 遅延比・ステレオ余裕 (1.98) x (host SR * 4) を収容できる最小の 2 の冪乗。
    const double maxEffectiveRate = newSampleRate * 4.0;
    const int neededSamples = static_cast<int>(std::ceil(maxEffectiveRate * TptFilterState::kFdnMaxDelaySec)) + 64;
    int newFdnSize = TptFilterState::kMinFdnBufSize;
    while (newFdnSize < neededSamples)
        newFdnSize <<= 1;

    state.fdnBufSize = newFdnSize;
    state.fdnBufMask = newFdnSize - 1;
    state.fdnBuffer.assign(static_cast<size_t>(TptFilterState::kFdnLines * 2 * newFdnSize), 0.0f);

    // ===== SR 依存タイムコンスタント係数の初期化 =====
    lastCoeffRate = 0.0;
    updateRateDependentCoeffs(newSampleRate);

    // ===== オーバーサンプラーの事前生成 (整数レイテンシ有効) =====
    using Osl = juce::dsp::Oversampling<float>;
    os2x = std::make_unique<Osl>(maxChannels, 1, Osl::filterHalfBandPolyphaseIIR, true, true);
    os4x = std::make_unique<Osl>(maxChannels, 2, Osl::filterHalfBandPolyphaseIIR, true, true);

    os2x->initProcessing(static_cast<size_t>(samplesPerBlock));
    os4x->initProcessing(static_cast<size_t>(samplesPerBlock));
    os2x->reset();
    os4x->reset();

    reset();
}

// ==========================================
// updateRateDependentCoeffs
// SR に依存するタイムコンスタント係数をまとめて更新する。
// prepare() と process()（OS 分岐の直前）の両方から呼ばれ、
// 実効サンプルレートが変わったときだけ再計算する。
// ==========================================
void TptFilter::updateRateDependentCoeffs(double effectiveRate)
{
    if (effectiveRate <= 0.0 || effectiveRate == lastCoeffRate)
        return;

    lastCoeffRate = effectiveRate;
    const float sr = (float)effectiveRate;

    // ----- AGC -----
    // τ_rms ≈ 4.5ms、τ_agc ≈ 45ms を SR によらず一定に保つ。
    // coef = 1 - exp(-1/(τ·SR)) で 1 極 IIR の平滑係数に変換。
    state.rmsCoef = 1.0f - std::exp(-1.0f / (0.0045f * sr));
    state.agcCoef = 1.0f - std::exp(-1.0f / (0.045f  * sr));

    // ----- MS-20 (Model 7) DC ブロッカー -----
    // y[n] = x[n] - x[n-1] + alpha·y[n-1] の極。
    // alpha = exp(-2π·fc/SR)、fc = 3.5Hz（実機フィードバック経路のコンデンサ相当）。
    // 旧実装の固定値 0.9995f では SR に比例して実効カットオフが上昇し、
    // 192kHz では約 15Hz まで持ち上がって低域が痩せていた。
    constexpr float kMs20DcCutoffHz = 3.5f;
    state.ms20DcAlpha = std::exp(-juce::MathConstants<float>::twoPi
                                 * kMs20DcCutoffHz / sr);

    // ----- Comb Filter (Model 6 V1.5.4) -----
    // Smooth delay time changes (tau = 4 ms) and keep damping cutoffs SR-invariant.
    state.combDelayCoef = 1.0f - std::exp(-1.0f / (0.004f * sr));
    state.combDampWarmAlpha = std::exp(-juce::MathConstants<float>::twoPi * 4500.0f / sr);
    state.combDampMetalAlpha = std::exp(-juce::MathConstants<float>::twoPi * 14000.0f / sr);

    // ----- FDN Reverb (Model 10 V1.5.5: SR-invariant damping + modulation) -----
    static constexpr float kFdnDampHz[4] = { 6500.0f, 3800.0f, 1800.0f, 11000.0f };
    for (int p = 0; p < 4; ++p)
        state.fdnDampAlpha[p] = std::exp(-juce::MathConstants<float>::twoPi * kFdnDampHz[p] / sr);

    static constexpr float kFdnLfoHz[TptFilterState::kFdnLines] = {
        0.19f, 0.27f, 0.34f, 0.43f, 0.51f, 0.62f, 0.71f, 0.83f
    };
    for (int i = 0; i < TptFilterState::kFdnLines; ++i)
        state.fdnDelayLfoInc[i] = kFdnLfoHz[i] / sr;

    // Control-rate smoothed random streams (golden-ratio rates in 0.05..0.30 Hz)
    const float ctrlRate = sr / static_cast<float>(TptFilterState::kFdnMatCtrlInterval);
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int k = 0; k < TptFilterState::kFdnRotStreams; ++k)
        {
            const float rateHz = 0.05f + 0.25f * std::fmod(static_cast<float>(k + ch * 12) * 0.6180339887f, 1.0f);
            const float a = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * rateHz / std::max(1.0f, ctrlRate));
            // 2-stage 1-pole LP output variance = a / (2 - a) * var(U[-1,1]) where var(U)=1/3
            const float stdEst = std::sqrt(std::max(1.0e-6f, (a * a) / ((2.0f - a) * 3.0f)));
            state.fdnMatStreams[ch][k].coeff = a;
            state.fdnMatStreams[ch][k].gain = 0.60f / stdEst;
        }
    }

    // ----- Disperser (Model 11 V1.5.5: per-sample g smoothing, tau = 3 ms) -----
    state.kiloSmoothCoef = 1.0f - std::exp(-1.0f / (0.003f * sr));
}

// ==========================================
// reset
// ==========================================
void TptFilter::reset()
{
    // SVF
    for (int stage = 0; stage < 8; ++stage)
        for (int ch = 0; ch < 2; ++ch) {
            state.s1[stage][ch] = 0.0f; state.s2[stage][ch] = 0.0f;
            state.sk_s1[stage][ch] = 0.0f; state.sk_s2[stage][ch] = 0.0f;
            state.ms20_dc_x1[stage][ch] = 0.0f; state.ms20_dc_y1[stage][ch] = 0.0f;
            state.dp_s1[stage][ch] = 0.0f; state.dp_s2[stage][ch] = 0.0f;
            for (int pole = 0; pole < 4; ++pole) state.zdfState[stage][ch][pole] = 0.0f;
            state.combWriteIdx[stage][ch] = 0; state.comb_ap_state[stage][ch] = 0.0f;
            state.combDampState[stage][ch] = 0.0f;
            std::fill(std::begin(state.combBuffer[stage][ch]),
                      std::end  (state.combBuffer[stage][ch]), 0.0f);
            state.pa_s[stage][ch] = 0.0f;
        }

    // Phased Array 拡張分 (stage 8〜15) のクリア
    for (int stage = 8; stage < 16; ++stage)
        for (int ch = 0; ch < 2; ++ch)
            state.pa_s[stage][ch] = 0.0f;

    for (int stage = 0; stage < 16; ++stage)
        for (int ch = 0; ch < 2; ++ch)
            state.pa_out_prev[stage][ch] = 0.0f;

    // Phaser / Kilo
    for (int stage = 0; stage < 16; ++stage)
        for (int ch = 0; ch < 2; ++ch) {
            state.ap_s[stage][ch] = 0.0f;
            state.kilo_s1[stage][ch] = 0.0f; state.kilo_s2[stage][ch] = 0.0f;
        }

    // Z-Plane
    for (int stage = 0; stage < 7; ++stage) {
        for (int ch = 0; ch < 2; ++ch) {
            state.zplane_s1[stage][ch] = 0.0f; state.zplane_s2[stage][ch] = 0.0f;
        }
        state.zp_fc[stage] = 1000.0f; state.zp_q[stage] = 0.707f;
    }

    // FDN Reverb (Model 10 V1.5.5: 8 lines + Givens random modulation)
    std::fill(state.fdnBuffer.begin(), state.fdnBuffer.end(), 0.0f);
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int s = 0; s < TptFilterState::kFdnLines; ++s)
        {
            state.fdnWriteIdx[s][ch] = 0;
            state.fdnLpState[s][ch] = 0.0f;
            state.fdnDelayLfoPhase[ch][s] = static_cast<float>(s) / static_cast<float>(TptFilterState::kFdnLines)
                + static_cast<float>(ch) * 0.31f;
        }
        state.fdnMatCtrlCounter[ch] = 0;
        for (int k = 0; k < TptFilterState::kFdnRotStreams; ++k)
        {
            uint32_t seed = 0x9E3779B9u * static_cast<uint32_t>(k + ch * 16 + 1);
            if (seed == 0u) seed = 1u;
            state.fdnMatStreams[ch][k].rngState = seed;
            state.fdnMatStreams[ch][k].lp1 = 0.0f;
            state.fdnMatStreams[ch][k].lp2 = 0.0f;
            state.fdnMatCosFrom[ch][k] = 1.0f;
            state.fdnMatCosTo[ch][k]   = 1.0f;
            state.fdnMatSinFrom[ch][k] = 0.0f;
            state.fdnMatSinTo[ch][k]   = 0.0f;
            state.fdnMatCos[ch][k]     = 1.0f;
            state.fdnMatSin[ch][k]     = 0.0f;
        }
    }
    state.kiloHasPrevG = false;

    // 決定論的ノイズシード初期化
    state.noiseRng[0] = 0x13579BDFu;
    state.noiseRng[1] = 0x2468ACE1u;
    state.svfHasPrevG = false;

    // Per-channel
    for (int ch = 0; ch < 2; ++ch) {
        state.rmsIn[ch] = 0.0f; state.rmsOut[ch] = 0.0f; state.agcGain[ch] = 1.0f;
        state.srrPhase[ch] = 0.0f; state.srrHeld[ch] = 0.0f; state.srrPrevHeld[ch] = 0.0f;
        state.combDelaySmoothed[ch] = 0.0f;
        state.ap_out_prev[ch] = 0.0f;
        state.lpgEnv[ch] = 0.0f; state.bodePhase[ch] = 0.0f;
        state.bodeOutPrev[ch] = 0.0f;
        state.hilbertDelayA[ch] = 0.0f;
        for (int f = 0; f < 4; ++f) { state.form_s1[f][ch] = 0.0f; state.form_s2[f][ch] = 0.0f; }
        for (int b = 0; b < TptFilterState::numModalBands; ++b) {
            state.modal_s1[b][ch] = 0.0f; state.modal_s2[b][ch] = 0.0f;
        }
        for (int h = 0; h < 4; ++h) {
            state.hilbertAx1[h][ch] = 0.0f; state.hilbertAx2[h][ch] = 0.0f;
            state.hilbertAy1[h][ch] = 0.0f; state.hilbertAy2[h][ch] = 0.0f;
            state.hilbertBx1[h][ch] = 0.0f; state.hilbertBx2[h][ch] = 0.0f;
            state.hilbertBy1[h][ch] = 0.0f; state.hilbertBy2[h][ch] = 0.0f;
        }
        // Nyquist Anti-alias: 最大8段分クリア
        for (int a = 0; a < 8; ++a) {
            state.aa_s1[a][ch] = 0.0f;
            state.aa_s2[a][ch] = 0.0f;
        }

        state.diodeFbHpfS[ch] = 0.0f;
        state.diodeHpfS[ch] = 0.0f;
    }

    // Wavefolder 2nd-order ADAA (Model 9 V1.5.5)
    for (int s = 0; s < 8; ++s)
        for (int c = 0; c < 2; ++c) {
            state.wf_x_z1[s][c] = 0.0;
            state.wf_x_z2[s][c] = 0.0;
            state.wf_g_z1[s][c] = 0.0;
        }

    // lastCutoff = -1.0f は強制再計算センチネル。lastRes は常に正値で初期化する。
    lastCutoff = -1.0f;
    lastRes = targetRes;
    state.smoothedDigitalCutoff = targetCutoff;
    state.currentCutoffVal = targetCutoff;
    state.currentResVal = targetRes;

    // 事前生成した両方をクリアしておく（切替時に古い状態が残らないように）
    if (os2x != nullptr) os2x->reset();
    if (os4x != nullptr) os4x->reset();
}

// ==========================================
// Parameter Setters
// ==========================================
void TptFilter::setModel(int newModel)
{
    if (state.filterModel == newModel) return;
    state.filterModel = newModel;
    if (newModel == 6 || newModel == 23)
    {
        state.combDelaySmoothed[0] = 0.0f;
        state.combDelaySmoothed[1] = 0.0f;
    }
    else if (newModel == 11)
    {
        state.kiloHasPrevG = false;
    }
    lastCutoff = -1.0f;
    // Auto モードではモデルごとに最適な OS ファクターへ切り替える。
    // 【V1.1.0】以前はここで rebuildOversampler() が走り、Model を回すたびに
    // オーディオスレッドで確保と解放が発生していた。現在は選択のみ。
    if (osMode == 1 && !osFactorForced)
        selectOsFactor(getAutoOsFactor(newModel));
}

void TptFilter::setCutoff(float newCutoff)
{
    targetCutoff = juce::jlimit(20.0f, 20000.0f, newCutoff);
}

void TptFilter::setResonance(float newResonance)
{
    targetRes = juce::jmax(0.1f, newResonance);
}

void TptFilter::setType(int newType)
{
    if (state.filterType != newType
        && (state.filterModel == 5 || state.filterModel == 8
            || state.filterModel == 11 || state.filterModel == 17
            || state.filterModel == 20))
        lastCutoff = -1.0f;
    state.filterType = newType;
}

void TptFilter::setSlope(int index)
{
    // slopeIdx が変わった場合（例: Accent Off→Low→High の切り替え）は
    // lastCutoff を無効化し、次の updateCoefficients で係数再計算を強制する。
    // ※ updateCoefficients は cutoff/res 変化がなければ早期 return するため、
    //   slopeIdx 変更だけでは TptFilter_Ladder::updateCoeffs が呼ばれない。
    if (state.slopeIdx != index)
        lastCutoff = -1.0f;

    // ===== TB-303 は Accent なので、変換は不要（index は常に 0,1,2）=====
    state.slopeIdx = index;  // 全モデル共通で、変換なし
    const int m = state.filterModel;

    if (m == 5 || m == 10 || m == 21 || m == 22 || m == 24 || m == 25)
    {
        // これらのモデルはStageをDSP内部で独自管理（slopeIdxは別の意味に転用）
        state.currentStages = 1; state.filterOrder = 2;
    }
    else if (m == 27)
    {
        // Nyquist Anti-alias: Slope = Stage数（急峻さ）
        //   0→2段(24dB/oct), 1→4段(48dB/oct), 2→6段(72dB/oct), 3→8段(96dB/oct)
        const int newStages = (index == 0) ? 2 : (index == 1) ? 4 : (index == 2) ? 6 : 8;

        // Stage数が実際に変わった場合のみ内部ステートをクリア。
        // ※ setSlope() は processBlock から毎ブロック呼ばれるため、
        //   無条件クリアにすると毎ブロックフィルターステートがリセットされ
        //   Model 27 がまともに機能しなくなる。必ず変化検出を挟むこと。
        if (newStages != state.currentStages)
        {
            state.currentStages = newStages;
            for (int s = 0; s < 8; ++s)
                for (int ch = 0; ch < 2; ++ch) {
                    state.aa_s1[s][ch] = 0.0f;
                    state.aa_s2[s][ch] = 0.0f;
                }
        }
        state.filterOrder = state.currentStages * 2;
    }
    else if (m == 8 || m == 11 || m == 26)
    {
        state.currentStages = (index == 0) ? 2 : (index == 1) ? 4 : (index == 2) ? 8 : 16;
        state.filterOrder = state.currentStages * 2;
    }
    else if (m >= 17 && m <= 20)
    {
        state.filterOrder = (index == 0) ? 2 : (index == 1) ? 4 : (index == 2) ? 8 : 16;
        state.currentStages = state.filterOrder / 2;
    }
    else if (m == 23)
    {
        // Waveguide: Slope → 反射段数 (1x/2x/4x/8x)
        // 段数変化時は combBuffer (遅延ライン) をクリアして過去の残響をフラッシュ。
        // Model 6 (Comb) と combBuffer を共用するため、同様のクリア処理が必要。
        // ※ setSlope() は毎ブロック呼ばれるが newStages != state.currentStages は
        //   ユーザー操作時のみ真となるため、高頻度クリアは発生しない。
        const int newStages = (index == 0) ? 1 : (index == 1) ? 2 : (index == 2) ? 4 : 8;
        if (newStages != state.currentStages)
        {
            state.currentStages = newStages;
            for (int s = 0; s < 8; ++s)
                for (int ch = 0; ch < 2; ++ch) {
                    state.combWriteIdx[s][ch] = 0;
                    state.comb_ap_state[s][ch] = 0.0f;
                    std::fill(std::begin(state.combBuffer[s][ch]),
                              std::end  (state.combBuffer[s][ch]), 0.0f);
                    state.s1[s][ch] = 0.0f;
                    state.s2[s][ch] = 0.0f;
                }
        }
        state.filterOrder = state.currentStages * 2;
    }
    else if (m == 0 || m == 3 || m == 4 || m == 6 || m == 7 || m == 9 ||
        m == 14 || m == 16)
    {
        state.currentStages = (index == 0) ? 1 : (index == 1) ? 2 : (index == 2) ? 4 : 8;
        state.filterOrder = state.currentStages * 2;
    }
    else if (m == 2)
    {
        state.currentStages = 1;
        state.filterOrder = 4;
    }
    else
    {
        state.currentStages = (index == 0) ? 1 : (index == 1) ? 1 : (index == 2) ? 2 : 4;
        state.filterOrder = state.currentStages * 4;
    }
    state.scalerSVF = (state.currentStages > 1)
        ? std::pow(0.6f, std::log2((float)state.currentStages)) : 1.0f;
    state.scalerMoog = (state.currentStages > 1)
        ? std::pow(0.7f, std::log2((float)state.currentStages)) : 1.0f;
    lastCutoff = -1.0f;
}

// ==========================================
// Oversampling
// ==========================================
void TptFilter::setOsMode(int mode)
{
    mode = juce::jlimit(0, 3, mode);
    osFactorForced = false;
    if (mode == osMode) return;
    osMode = mode;
    int newFactor = 0;
    switch (osMode) {
    case 0: newFactor = 0;                                       break;
    case 1: newFactor = getAutoOsFactor(state.filterModel);      break;
    case 2: newFactor = 1;                                       break;
    case 3: newFactor = 2;                                       break;
    }
    selectOsFactor(newFactor);
}

void TptFilter::setForcedOsFactor(int factor)
{
    osFactorForced = true;
    selectOsFactor(factor);
}

// ==========================================
// selectOsFactor
// OS ファクターを切り替える。事前生成済みのインスタンスを選び直すだけで、
// 確保・解放・システムコールを一切行わないためオーディオスレッドから安全。
// ==========================================
void TptFilter::selectOsFactor(int newFactor)
{
    newFactor = juce::jlimit(0, 2, newFactor);
    if (newFactor == currentOsFactor) return;

    currentOsFactor = newFactor;
    lastCutoff = -1.0f;   // 実効レートが変わるので係数を再計算させる

    // 切り替え先の内部状態をクリアして、前回使用時の残響が漏れるのを防ぐ。
    // reset() はフィルター状態のゼロクリアのみで確保を伴わない。
    if (auto* os = activeOversampler())
        os->reset();
}

int TptFilter::getOsLatencySamples() const
{
    auto* os = activeOversampler();
    return (os != nullptr) ? juce::roundToInt(os->getLatencyInSamples()) : 0;
}

float TptFilter::getExactOsLatencySamples() const
{
    auto* os = activeOversampler();
    return (os != nullptr) ? os->getLatencyInSamples() : 0.0f;
}

int TptFilter::getOsLatencySamplesForFactor(int factor) const
{
    switch (factor)
    {
    case 1:  return (os2x != nullptr) ? juce::roundToInt(os2x->getLatencyInSamples()) : 0;
    case 2:  return (os4x != nullptr) ? juce::roundToInt(os4x->getLatencyInSamples()) : 0;
    default: return 0;
    }
}

int TptFilter::getAutoOsFactor(int m) noexcept
{
    if (m == 9) return 2;
    if (m == 1 || m == 2 || m == 3 || m == 4 || m == 6 || m == 7 ||
        m == 8 || m == 10 || m == 12 || m == 13 || m == 14 || m == 15 || m == 16) return 1;
    // Model 10 (FDN Reverb): SVF プリフィルターの共鳴エイリアシング低減のため 2× OS
    return 0;
}

void TptFilter::updateCoefficients()
{
    float smoothCoef = 1.0f - std::exp(-1.0f / (0.01f * (state.sampleRate / 16.0f)));
    state.smoothedDigitalCutoff += smoothCoef * (targetCutoff - state.smoothedDigitalCutoff);
    float currentRes = lastRes + smoothCoef * (targetRes - lastRes);

    if (std::abs(state.smoothedDigitalCutoff - lastCutoff) < 0.01f &&
        std::abs(currentRes - lastRes) < 0.001f)
        return;

    state.currentCutoffVal = state.smoothedDigitalCutoff;
    state.currentResVal = currentRes;

    const int m = state.filterModel;

    if (m == 5 || m == 21 || m == 22)
        TptFilter_AnalogEmulation::updateCoeffs(state);
    else if (m >= 17 && m <= 20)
        TptFilter_DigitalPrecision::updateCoeffs(state);
    else if (m == 8 || m == 11 || m == 25)
        TptFilter_Spectral::updateCoeffs(state);
    else if (m == 2)
        TptFilter_Ladder::updateCoeffs(state);
    else
    {
        float maxSafeFreq = (float)state.sampleRate * 0.45f;
        float safeCutoff = std::clamp(state.smoothedDigitalCutoff, 20.0f, maxSafeFreq);
        float wd = juce::MathConstants<float>::pi * safeCutoff / (float)state.sampleRate;
        state.g = std::tan(wd);
        state.ladderG = state.g / (1.0f + state.g);

        if (m == 0 || m == 3 || m == 14)
        {
            // Model 0 / 3 / 14 (CS-80 IG00156): Vicanek-TPT matched LP correction.
            // CS-80 caps Q around 8.5 for its signature vocal bark without self-osc runaway.
            float adjRes;
            if (m == 14)
                adjRes = juce::jmap(juce::jlimit(0.1f, 10.0f, currentRes), 0.1f, 10.0f, 0.5f, 8.5f);
            else
                adjRes = std::max((state.currentStages > 1) ? 0.5f : 0.35f, currentRes * state.scalerSVF);
            const float baseR = 1.0f / (2.0f * adjRes);
            if (state.filterType == 0)
            {
                const float wNyq = (static_cast<float>(state.sampleRate) * 0.5f) / safeCutoff;
                const float d1 = 1.0f - wNyq * wNyq;
                const float d2 = wNyq / adjRes;
                const float aNyq = 1.0f / std::sqrt(d1 * d1 + d2 * d2);
                state.svfNyqMatch = aNyq;
                state.R = baseR * (1.0f + aNyq);
            }
            else
            {
                state.svfNyqMatch = 0.0f;
                state.R = baseR;
            }
            state.h = 1.0f / (1.0f + 2.0f * state.R * state.g + state.g * state.g);
        }
        else if (m == 4 || m == 6 || m == 7 || m == 9 ||
                 m == 16 || m == 21 || m == 23 || m == 26 || m == 27)
        {
            float adjRes = currentRes * ((m != 7 && m != 14 && m != 21) ? state.scalerSVF : 1.0f);
            state.R = 1.0f / (2.0f * adjRes);
            state.h = 1.0f / (1.0f + 2.0f * state.R * state.g + state.g * state.g);
            state.svfNyqMatch = 0.0f;
        }
        else if (m == 10)
        {
            // FDN Reverb: SVF プリフィルター用係数（固定 Q=1.2、Cutoff が filter 周波数）
            // Res は Decay（フィードバック量）として使用するため Q には反映しない
            state.R = 1.0f / (2.0f * 1.2f);
            state.h = 1.0f / (1.0f + 2.0f * state.R * state.g + state.g * state.g);
        }

        // Model 4 Bitcrush: ビット深度から量子化ステップ数を事前計算してキャッシュ。
        // processSample() 内で std::pow を呼ぶとリアルタイム安全性が損なわれるため、
        // updateCoefficients()（係数変化時のみ呼ばれる）でここで一度だけ計算する。
        if (m == 4)
        {
            // V1.5.3 (4-B): lower bit floor raised 2 -> 3 bits so tails stay musical.
            float bits = juce::jmap(currentRes, 0.1f, 10.0f, 16.0f, 3.0f);
            state.srrBitSteps = std::pow(2.0f, bits);
        }
        else if (m == 1 || m == 12 || m == 13 || m == 15)
        {
            // r_scale: SSM2040=4.8 (hot greasy self-osc), Moog/CEM/Jupiter=4.5
            float r_scale = (m == 13) ? 4.8f : 4.5f;
            state.ladderRes = juce::jmap(currentRes, 0.1f, 10.0f, 0.0f, r_scale)
                * state.scalerMoog;
        }
    }

    lastCutoff = state.smoothedDigitalCutoff;
    lastRes = currentRes;
}

float TptFilter::processSample(int ch, float x)
{
    const int m = state.filterModel;

    // ===== 共通前処理: comp =====
    // Model 0, 1, 2, 3, 9 (Drive direct), 11 (Disperser unity) は除外
    float comp = 1.0f;
    if (m == 4 || m == 5 || m == 6 || m == 16 || m == 26)
        comp = 1.0f + state.currentResVal * 0.1f;
    else if (m == 7)
        comp = 1.0f + state.currentResVal * 0.15f;
    x *= comp;

    // ===== Bitcrush / SRR (V1.5.3: TPDF dither + soft clock-edge interpolation) =====
    if (m == 4)
    {
        auto nextUnit = [](uint32_t& rng) noexcept -> float
        {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return static_cast<float>(rng & 0x00FFFFFFu) * (1.0f / 16777216.0f);
        };

        const float phaseInc = state.currentCutoffVal / static_cast<float>(state.sampleRate);
        state.srrPhase[ch] += phaseInc;
        if (state.srrPhase[ch] >= 1.0f)
        {
            state.srrPrevHeld[ch] = state.srrHeld[ch];
            state.srrPhase[ch] -= std::floor(state.srrPhase[ch]);
            // TPDF dither in [-1, +1] LSB (std 2-LSB peak-to-peak decorrelated dither)
            const float dither = nextUnit(state.noiseRng[ch]) - nextUnit(state.noiseRng[ch]);
            state.srrHeld[ch] = std::round(x * state.srrBitSteps + dither) / state.srrBitSteps;
        }
        // Soft clock-edge transition on the wrap sample (reduces harsh non-integer jitter)
        if (state.srrPhase[ch] < phaseInc && phaseInc > 1.0e-6f)
        {
            const float alpha = juce::jlimit(0.0f, 1.0f, state.srrPhase[ch] / phaseInc);
            x = state.srrPrevHeld[ch] + alpha * (state.srrHeld[ch] - state.srrPrevHeld[ch]);
        }
        else
        {
            x = state.srrHeld[ch];
        }
    }

    // ===== RMS 入力 (SR 依存係数: prepare() で計算済み) =====
    state.rmsIn[ch] += state.rmsCoef * ((x * x) - state.rmsIn[ch]);

    // ===== カテゴリ dispatch =====
    float out = 0.0f;
    if (m == 0 || m == 3 || m == 4 || m == 6 || m == 7 || m == 9 || m == 14 || m == 16 || m == 23)
        out = TptFilter_SVF::processSample(ch, x, state);
    else if (m == 1 || m == 2 || m == 12 || m == 13 || m == 15)
        out = TptFilter_Ladder::processSample(ch, x, state);
    else if (m == 5 || m == 21 || m == 22 || m == 27)
        out = TptFilter_AnalogEmulation::processSample(ch, x, state);
    else if (m >= 17 && m <= 20)
        out = TptFilter_DigitalPrecision::processSample(ch, x, state);
    else if (m == 8 || m == 11 || m == 24 || m == 25 || m == 26)
        out = TptFilter_Spectral::processSample(ch, x, state);
    else if (m == 10)
        out = TptFilter_Experimental::processSample(ch, x, state);
    else
        out = x;

    // ===== RMS 出力 + AGC =====
    state.rmsOut[ch] += state.rmsCoef * ((out * out) - state.rmsOut[ch]);

    float targetGain = 1.0f;
    if (state.rmsOut[ch] > 1e-8f) {
        targetGain = std::sqrt((state.rmsIn[ch] + 1e-8f) / (state.rmsOut[ch] + 1e-8f));
        targetGain = juce::jlimit(0.1f, 15.0f, targetGain);
    }
    state.agcGain[ch] += state.agcCoef * (targetGain - state.agcGain[ch]);

    float finalGain = state.agcGain[ch];

    // ===== model 0 (CleanSVF): AGC バイパス =====
    // CleanSVF は線形フィルターなので AGC は不要。
    // AGC がゲインを時変にすると PluginDoctor などの LTI 解析ツールが
    // 逆畳み込みに失敗し「カーブなし」になる。
    // state の更新（rmsOut / agcGain）は継続することで、
    // 他モデルへ切り替えた際の不連続を防ぐ。
    if (m == 0)
    {
        finalGain = 1.0f;
    }
    else if (m == 1 || m == 2 || m == 12 || m == 13 || m == 15)
    {
        float k_norm;
        if (m == 2) {
            k_norm = juce::jmap(state.currentResVal, 0.1f, 10.0f, 0.0f, 1.0f);
        }
        else {
            float r_scale = (m == 13) ? 4.8f : 4.5f;
            k_norm = (r_scale > 0.0f) ? (state.ladderRes / r_scale) : 0.0f;
        }
        k_norm = juce::jlimit(0.0f, 1.0f, k_norm);

        if (k_norm > 0.85f) {
            float bypassFactor = juce::jlimit(0.0f, 1.0f, (k_norm - 0.85f) * 10.0f);
            state.agcGain[ch] = state.agcGain[ch] * (1.0f - bypassFactor * 0.01f)
                + 1.0f * (bypassFactor * 0.01f);
            finalGain = state.agcGain[ch] * (1.0f - bypassFactor)
                + 1.0f * bypassFactor;
        }
    }
    return out * finalGain;
}


   // ==========================================
// process（OS 対応）
// ==========================================
void TptFilter::process(juce::AudioBuffer<float>& buffer)
{
    int numSamples = buffer.getNumSamples();
    int numChannels = juce::jmin(buffer.getNumChannels(), maxChannels);

    auto* oversampler = activeOversampler();

    if (oversampler == nullptr || currentOsFactor == 0)
    {
        // OS 無効: 実効レート = ホスト SR
        updateRateDependentCoeffs(state.sampleRate);

        float* wp[2] = { nullptr, nullptr };
        for (int ch = 0; ch < numChannels; ++ch) wp[ch] = buffer.getWritePointer(ch);
        float gInterp = state.svfHasPrevG ? state.svfPrevG : state.g;
        float gStep = 0.0f;
        for (int i = 0; i < numSamples; ++i) {
            if (i % 16 == 0) {
                const float gBefore = state.g;
                updateCoefficients();
                if (state.filterModel == 0) {
                    if (!state.svfHasPrevG) {
                        gInterp = state.g;
                        state.svfHasPrevG = true;
                        gStep = 0.0f;
                    } else {
                        const int span = juce::jmin(16, numSamples - i);
                        gInterp = gBefore;
                        gStep = (state.g - gBefore) / static_cast<float>(span);
                    }
                }
            }
            if (state.filterModel == 0) {
                gInterp += gStep;
                const float savedG = state.g;
                const float savedH = state.h;
                state.g = gInterp;
                state.h = 1.0f / (1.0f + 2.0f * state.R * gInterp + gInterp * gInterp);
                for (int ch = 0; ch < numChannels; ++ch)
                    wp[ch][i] = processSample(ch, wp[ch][i]);
                state.svfPrevG = gInterp;
                state.g = savedG;
                state.h = savedH;
            } else {
                for (int ch = 0; ch < numChannels; ++ch)
                    wp[ch][i] = processSample(ch, wp[ch][i]);
            }
        }
        return;
    }

    juce::dsp::AudioBlock<float> block(buffer);
    auto oversampledBlock = oversampler->processSamplesUp(block);

    int osN = static_cast<int>(oversampledBlock.getNumSamples());
    int osCh = juce::jmin(static_cast<int>(oversampledBlock.getNumChannels()), maxChannels);

    double savedRate = state.sampleRate;
    state.sampleRate = savedRate * std::pow(2.0, static_cast<double>(currentOsFactor));
    lastCutoff = -1.0f;

    // OS 有効: processSample() は OS 後のレートで走るため、
    // AGC / MS-20 DC ブロッカーの係数も OS 後レート基準に切り替える。
    // （OS ファクター変更時にのみ std::exp が走る）
    updateRateDependentCoeffs(state.sampleRate);

    for (int i = 0; i < osN; ++i) {
        if (i % 16 == 0) updateCoefficients();
        for (int ch = 0; ch < osCh; ++ch) {
            float* p = oversampledBlock.getChannelPointer(ch);
            p[i] = processSample(ch, p[i]);
        }
    }

    state.sampleRate = savedRate;
    lastCutoff = -1.0f;
    oversampler->processSamplesDown(block);
}
