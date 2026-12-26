// ==========================================
// UI/FilterVisualizer.cpp   （V1.1.0 全面改訂）
// ==========================================
#include "FilterVisualizer.h"
#include "ColorPalette.h"
#include "../PluginProcessor.h"
#include "../DSP/MorphEngine.h"
#include "../DSP/TptFilterState.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace
{
    // ---- dB 軸 ----
    // C1-continuous log1p compression above 0 dB (slope matches linear -96..0 dB side).
    constexpr float kDbMax = 72.0f;
    constexpr float kDbMin = -96.0f;
    constexpr float kZeroT = 0.30f;
    constexpr float kLogC  = 0.02506783f;

    constexpr float kFreqMin = 20.0f;
    constexpr float kFreqMax = 20000.0f;

    const char* const kSuffix[4] = { "A", "B", "C", "D" };
}

// ==========================================================================
FilterVisualizer::FilterVisualizer(QuadMorphFilterAudioProcessor& p)
    : processor(p)
{
    startTimerHz(45);
}

FilterVisualizer::~FilterVisualizer()
{
    stopTimer();   // Timer は必ずデストラクタ最優先で停止（CLAUDE.md §3）
}

// ==========================================================================
// 軸変換
// ==========================================================================
float FilterVisualizer::freqToX(float f, juce::Rectangle<float> r) noexcept
{
    const float t = std::log10(juce::jlimit(kFreqMin, kFreqMax, f) / kFreqMin) / 3.0f;
    return r.getX() + t * r.getWidth();
}

float FilterVisualizer::dbToNormalizedY(float db) noexcept
{
    db = juce::jlimit(kDbMin, kDbMax, db);

    float t;
    if (db >= 0.0f)
        t = kZeroT * (1.0f - std::log1p(kLogC * db) / std::log1p(kLogC * kDbMax));
    else
        t = kZeroT + (1.0f - kZeroT) * (-db / -kDbMin);

    return juce::jlimit(0.0f, 1.0f, t);
}

float FilterVisualizer::dbToY(float db, juce::Rectangle<float> r) noexcept
{
    return r.getY() + dbToNormalizedY(db) * r.getHeight();
}

// ==========================================================================
// paint 冒頭のパラメータ読み取り
//   ピクセルループの中で APVTS を引くと 1 フレームあたり数千回の
//   文字列連結＋ハッシュ検索が走るため、ここで 1 回だけまとめて読む。
// ==========================================================================
void FilterVisualizer::readSnapshots()
{
    auto& apvts = processor.apvts;
    auto raw = [&apvts](const juce::String& id) { return apvts.getRawParameterValue(id)->load(); };

    // ---- LFO 2 / 3（Cutoff / Reso 変調）の 4 方向成分 ----
    const auto cPos = processor.getLfoPos(1);
    const auto rPos = processor.getLfoPos(2);
    const auto lfo2Mod4 = processor.getLfoMod4(1);
    const auto lfo3Mod4 = processor.getLfoMod4(2);

    const bool cutIsRand1 = ((int)raw("lfo2wave") == 3) && (raw("lfo2en") > 0.5f);
    const bool resIsRand1 = ((int)raw("lfo3wave") == 3) && (raw("lfo3en") > 0.5f);
    const bool cutUseMod4 = cutIsRand1 || processor.isLfoSpreadActive(1);
    const bool resUseMod4 = resIsRand1 || processor.isLfoSpreadActive(2);

    // DSP 側と同じ関数を使うので、表示と実音が必ず一致する
    const auto cM = MorphEngine::computeModulation(cPos, lfo2Mod4, cutUseMod4);
    const auto rM = MorphEngine::computeModulation(rPos, lfo3Mod4, resUseMod4);

    // ---- XY Depth / Cutoff Algo (sync with processBlock) ----
    const auto mPos = processor.getLfoPos(0);
    const int cutoffAlgo = juce::roundToInt(raw("cutoffAlgo"));
    float xyCutoff, xyRes;
    if (cutoffAlgo == 1)
    {
        const float devX = (mPos.x - 0.5f) * 2.0f;
        const float devY = (0.5f - mPos.y) * 2.0f;
        xyCutoff = 632.0f * std::pow(2.0f, devX * 4.0f);
        xyRes = 1.0f * std::pow(2.0f, devY * 2.0f);
    }
    else if (cutoffAlgo == 2)
    {
        const float devX = (mPos.x - 0.5f) * 2.0f;
        const float devY = (0.5f - mPos.y) * 2.0f;
        const float octX = (devX >= 0.0f) ? devX * 5.0f : devX * 3.0f;
        const float octY = (devY >= 0.0f) ? devY * 3.0f : devY * 2.0f;
        xyCutoff = 632.0f * std::pow(2.0f, octX);
        xyRes = 1.0f * std::pow(2.0f, octY);
    }
    else
    {
        xyCutoff = 20.0f * std::pow(1000.0f, mPos.x);
        xyRes = 0.1f + (1.0f - mPos.y) * 9.9f;
    }
    xyCutoff = juce::jlimit(20.0f, 20000.0f, xyCutoff);
    xyRes = juce::jlimit(0.1f, 10.0f, xyRes);
    const float xyDepth = juce::jlimit(0.0f, 1.0f, raw("xyDepth") / 100.0f);
    const bool  xyActive = (xyDepth > 1.0e-4f);

    const double srRaw = processor.getSampleRate();
    const float hostSr = (srRaw > 1000.0) ? static_cast<float>(srRaw) : 48000.0f;

    // ---- Solo 状態（DSP 側と同じく Enable より優先）----
    soloIdx = processor.soloFilter.load();
    if (soloIdx < 0 || soloIdx > 3) soloIdx = -1;

    // ---- 各フィルターの状態 ----
    int enabledCount = 0;
    for (int i = 0; i < 4; ++i)
    {
        const juce::String s = kSuffix[i];
        auto& sn = snap[(size_t)i];

        // Solo 中は該当フィルターのみ有効。Enable が off でも鳴らすため
        // ここでも強制的に true にして、表示と実音を一致させる。
        sn.enabled = (soloIdx >= 0) ? (i == soloIdx)
                                    : (raw("enable" + s) > 0.5f);
        if (sn.enabled) ++enabledCount;

        sn.model = juce::roundToInt(raw("model" + s));
        sn.slope = juce::roundToInt(raw("slope" + s));
        sn.type = juce::roundToInt(raw("type" + s));
        sn.sampleRate = hostSr;

        const int cutSrc = juce::jlimit(0, 4, juce::roundToInt(raw("lfoCutSrc" + s)));
        const int resSrc = juce::jlimit(0, 4, juce::roundToInt(raw("lfoResSrc" + s)));

        float baseCutoff = raw("cutoff" + s);
        float baseRes = raw("res" + s);
        if (xyActive)
        {
            baseCutoff *= std::pow(xyCutoff / baseCutoff, xyDepth);
            baseRes    *= std::pow(xyRes    / baseRes,    xyDepth);
        }

        sn.cutoff = (cutSrc > 0)
            ? MorphEngine::applyFrequencyMod(baseCutoff, cM[(size_t)(cutSrc - 1)])
            : baseCutoff;
        sn.res = (resSrc > 0)
            ? MorphEngine::applyResonanceMod(baseRes, rM[(size_t)(resSrc - 1)])
            : baseRes;

        sn.cutoff = juce::jlimit(kFreqMin, kFreqMax, sn.cutoff);
        sn.res = juce::jlimit(0.1f, 10.0f, sn.res);
        sn.weight = 0.0f;
    }

    // ---- モーフの重み（processBlock と同一アルゴリズム）----
    std::array<float, 4> wMix{};

    if (enabledCount <= 1)
    {
        for (int i = 0; i < 4; ++i)
            wMix[(size_t)i] = snap[(size_t)i].enabled ? 1.0f : 0.0f;
    }
    else
    {
        switch ((int)raw("morphBlend"))
        {
            case 1:  wMix = MorphEngine::computeLinearWMix(mPos.x, mPos.y);     break;
            case 2:  wMix = MorphEngine::computeSmoothstepWMix(mPos.x, mPos.y); break;
            case 3:  wMix = MorphEngine::computeRadialWMix(mPos.x, mPos.y);     break;
            default: wMix = MorphEngine::computeEqualPowerWMix(mPos.x, mPos.y); break;
        }

        float sumSq = 0.0f;
        for (int i = 0; i < 4; ++i)
            if (snap[(size_t)i].enabled) sumSq += wMix[(size_t)i] * wMix[(size_t)i];

        if (sumSq > 1.0e-8f)
        {
            const float norm = 1.0f / std::sqrt(sumSq);
            for (int i = 0; i < 4; ++i)
                if (snap[(size_t)i].enabled) wMix[(size_t)i] *= norm;
        }
    }

    for (int i = 0; i < 4; ++i)
        snap[(size_t)i].weight = snap[(size_t)i].enabled ? wMix[(size_t)i] : 0.0f;
}

// ==========================================================================
// 周波数応答（全 28 モデル）
//   V1.0.0 の実装をそのまま関数へ切り出したもの。数式は一切変更していない。
// ==========================================================================
float FilterVisualizer::magnitudeFor(float freq, const Snapshot& sn)
{
    if (!sn.enabled) return 0.0f;

    const int modelIdx = sn.model;
    const int slopeIdx = sn.slope;
    const int t = sn.type;
    const float fc = sn.cutoff;
    const float res = sn.res;

    const float freqLimit = fc;
    const float w_norm = freq / freqLimit;
    const float w2 = w_norm * w_norm;

    float mag = 1.0f;

    if (modelIdx == 0 || modelIdx == 3 || modelIdx == 4 || modelIdx == 9 || modelIdx == 16)
    {
        const int stages = (slopeIdx == 0) ? 1 : (slopeIdx == 1) ? 2 : (slopeIdx == 2) ? 4 : 8;
        float adjustedRes = res;
        if (stages > 1)
            adjustedRes = res * std::pow(0.6f, std::log2((float)stages));
        if (modelIdx == 0 || modelIdx == 3)
            adjustedRes = std::max((stages > 1) ? 0.5f : 0.35f, adjustedRes);
        const float d = 1.0f / juce::jlimit(0.1f, 10.0f, adjustedRes);
        const float den = std::sqrt(std::pow(1.0f - w2, 2.0f) + std::pow(w_norm * d, 2.0f));
        float m = 1.0f / den;
        if (t == 1)
        {
            m *= w_norm;
            if (modelIdx == 0 || modelIdx == 4) m *= d; // unity-peak BP (2*R*bp)
        }
        else if (t == 2) m *= w2;
        else if (t == 3) m *= std::abs(1.0f - w2);
        mag = std::pow(m, (float)stages);
        if (modelIdx == 4 || modelIdx == 16)
            mag *= (1.0f + res * 0.1f);
    }
    else if (modelIdx == 14)
    {
        // CS-80 IG00156 V1.5.6: damping-controlled SVF, Q capped at 8.5
        const float qEff = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.5f, 8.5f);
        const float d = 1.0f / qEff;
        const float den = std::sqrt(std::pow(1.0f - w2, 2.0f) + std::pow(w_norm * d, 2.0f));
        mag = 1.0f / den;
        if (t == 2)      mag *= w2;
        else if (t != 0) mag *= std::abs(1.0f - w2);
    }
    else if (modelIdx == 23)
    {
        // Waveguide: コム状共鳴スペクトル
        const int stages = (slopeIdx == 0) ? 1 : (slopeIdx == 1) ? 2 : (slopeIdx == 2) ? 4 : 8;
        const float sr = (sn.sampleRate > 1000.0f) ? sn.sampleRate : 48000.0f;
        const float delaySamples = sr / juce::jlimit(20.0f, 20000.0f, fc);
        const float fb = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, 0.99f);
        const float wD = 2.0f * juce::MathConstants<float>::pi * freq * (delaySamples / sr);
        const float comb_mag = 1.0f / std::sqrt(1.0f + fb * fb - 2.0f * fb * std::cos(wD));
        const float mm = (t == 0) ? comb_mag : (0.5f + 0.5f * comb_mag);
        mag = std::pow(mm, (float)stages);
    }
    else if (modelIdx == 1 || modelIdx == 12 || modelIdx == 13 || modelIdx == 15)
    {
        // Moog (1) / CEM3320 (12) / SSM2040 (13) / Jupiter IR3109 (15): ZDF-NR 4-stage ladder
        const float r_scale  = (modelIdx == 13) ? 4.8f : 4.5f;
        const float bassComp = (modelIdx == 1) ? 0.45f
                             : (modelIdx == 12) ? 0.20f
                             : (modelIdx == 13) ? 0.30f : 0.55f;
        const float r_moog   = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, r_scale);
        if (slopeIdx == 0)
        {
            const float k = r_moog * 0.45f;
            const float re = 1.0f - w2 + k;
            const float im = 2.0f * w_norm;
            const float den = std::max(std::sqrt(re * re + im * im), 0.005f);
            mag = 1.0f / den;
            if (t == 1)      mag *= 2.0f * w_norm;
            else if (t == 2) mag *= w2;
            else if (t == 3) mag *= std::abs(1.0f - w2);
            mag *= (1.0f + bassComp * k);
        }
        else
        {
            const int cascade = (slopeIdx == 1) ? 1 : (slopeIdx == 2) ? 2 : 4;
            const float r_sc = r_moog * std::pow(0.7f, std::log2((float)cascade));
            const float real_p = std::pow(1.0f - w2, 2.0f) - 4.0f * w2 + r_sc;
            const float imag_p = 4.0f * w_norm * (1.0f - w2);
            const float denom = std::max(std::sqrt(real_p * real_p + imag_p * imag_p), 0.005f);
            mag = 1.0f / denom;
            if (t == 1)      mag *= 4.0f * w_norm * std::sqrt(w2 + 4.0f);
            else if (t == 2) mag *= w2 * w2;
            else if (t == 3) mag *= (1.0f + w2 * w2);
            mag = std::pow(mag, (float)cascade);
            mag *= (1.0f + bassComp * r_sc);
        }
        mag = std::min(mag, 1000.0f);
    }
    else if (modelIdx == 2)
    {
        // TB-303 V2: coupled 18nF/33nF ladder + 160 Hz feedback-path HPF + Accent
        static constexpr float accentPhi[3] = { 1.0f, 1.21f, 1.56f };
        static constexpr float kMaxTab[3]   = { 18.5f, 21.0f, 23.5f };
        static constexpr float accDriveTab[3] = { 1.15f, 1.55f, 2.10f };
        const int accIdx = juce::jlimit(0, 2, slopeIdx);
        const float fcPole = juce::jlimit(20.0f, 20000.0f, (fc * accentPhi[accIdx]) / 1.421f);
        const float k = juce::jlimit(0.0f, kMaxTab[accIdx],
            juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, kMaxTab[accIdx]));
        const float w = freq / fcPole;
        const float tau1 = 18.0f / 33.0f;

        using cf = std::complex<float>;
        const cf d0(2.0f, tau1 * w), d1(2.0f, w), d2(2.0f, w), d3(1.0f, w);
        const cf m0 = -1.0f / d0;
        const cf dp1 = d1 + m0;
        const cf r1 = -m0;
        const cf m1 = -1.0f / dp1;
        const cf dp2 = d2 + m1;
        const cf r2 = -m1 * r1;
        const cf m2 = -1.0f / dp2;
        const cf dp3 = d3 + m2;
        const cf r3 = -m2 * r2;
        const cf y4 = r3 / dp3;

        const float wHp = freq / 160.0f;
        const cf hFb = cf(0.0f, wHp) / cf(1.0f, wHp);
        const cf hCl = (y4 * accDriveTab[accIdx]) / (cf(1.0f, 0.0f) + k * hFb * y4);
        const float hpf8 = (freq / 8.0f) / std::sqrt(1.0f + (freq / 8.0f) * (freq / 8.0f));

        mag = std::abs(hCl) * hpf8 * 0.9f;
        mag = std::min(mag, 1000.0f);
    }
    else if (modelIdx == 5)
    {
        // Formant (Vowel) V1.5.3: 4-band Klatt BW + VTL + phase-coherent alternating sum
        float v = juce::jlimit(0.0f, 4.0f,
            juce::jmap(std::log10(freqLimit), std::log10(20.0f), std::log10(20000.0f), 0.0f, 4.0f));
        int idx_v = static_cast<int>(v);
        float frac = v - static_cast<float>(idx_v);
        if (idx_v >= 4) { idx_v = 3; frac = 1.0f; }

        const float vtl = TptFilterState::FormantTable::vtlScale[juce::jlimit(0, 3, t)];
        const float bwScale = std::pow(10.0f,
            juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.35f, -0.75f));
        const float sr = (sn.sampleRate > 1000.0f) ? sn.sampleRate : 48000.0f;
        const float maxSafeFreq = sr * 0.45f;

        std::complex<float> sum(0.0f, 0.0f);
        for (int f = 0; f < 4; ++f)
        {
            const float fBase = TptFilterState::FormantTable::fHz[f][idx_v]
                + (TptFilterState::FormantTable::fHz[f][idx_v + 1] - TptFilterState::FormantTable::fHz[f][idx_v]) * frac;
            const float bwBase = TptFilterState::FormantTable::bwHz[f][idx_v]
                + (TptFilterState::FormantTable::bwHz[f][idx_v + 1] - TptFilterState::FormantTable::bwHz[f][idx_v]) * frac;

            const float fEff = juce::jlimit(20.0f, maxSafeFreq, fBase * vtl);
            const float bwEff = juce::jmax(15.0f, bwBase * vtl * bwScale);
            const float qEff = juce::jlimit(1.0f, 45.0f, fEff / bwEff);

            const float w_f = freq / fEff;
            const std::complex<float> num(0.0f, w_f / qEff);
            const std::complex<float> den(1.0f - w_f * w_f, w_f / qEff);
            sum += (num / den) * TptFilterState::FormantTable::gains[f];
        }
        mag = std::abs(sum);
    }
    else if (modelIdx == 6)
    {
        // Comb Filter V1.5.4: per-type LP damping reflected for Warm/Metal
        const int stages = (slopeIdx == 0) ? 1 : (slopeIdx == 1) ? 2 : (slopeIdx == 2) ? 4 : 8;
        const float sr = (sn.sampleRate > 1000.0f) ? sn.sampleRate : 48000.0f;
        const float delaySamples = sr / freqLimit;
        float fb = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, 0.95f);
        if (t == 1 || t == 3) fb = -fb;
        const float wD = 2.0f * juce::MathConstants<float>::pi * freq * (delaySamples / sr);
        const std::complex<float> zD(std::cos(wD), -std::sin(wD));
        float m = 1.0f;
        if (t == 0)
        {
            const std::complex<float> hLp = 1.0f / std::complex<float>(1.0f, freq / 4500.0f);
            m = 1.0f / std::max(0.02f, std::abs(std::complex<float>(1.0f, 0.0f) - fb * hLp * zD));
        }
        else if (t == 1)
        {
            const std::complex<float> hLp = 0.75f + 0.25f / std::complex<float>(1.0f, freq / 14000.0f);
            m = 1.0f / std::max(0.02f, std::abs(std::complex<float>(1.0f, 0.0f) - fb * hLp * zD));
        }
        else
        {
            m = std::abs(std::complex<float>(1.0f, 0.0f) + fb * zD);
        }
        mag = std::pow(m, (float)stages);
    }
    else if (modelIdx == 7)
    {
        // MS-20 Korg35 Sallen-Key V1.5.4: H(s) = {1, s, s^2, 1+s^2} / (s^2 + (2-k)s + 1)
        const int stages = (slopeIdx == 0) ? 1 : (slopeIdx == 1) ? 2 : (slopeIdx == 2) ? 4 : 8;
        const float kMax = (stages > 1) ? 2.40f : 2.85f;
        const float ms_k = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, kMax);
        // Diode clipping saturates self-oscillation beyond k=2.0 instead of dropping Q.
        const float damp = (ms_k >= 1.95f) ? 0.05f : (2.0f - ms_k);
        const float den = std::sqrt(std::pow(1.0f - w2, 2.0f) + std::pow(w_norm * damp, 2.0f));
        float m = 1.0f / std::max(0.005f, den);
        if (t == 1) m *= w_norm;
        else if (t == 2) m *= w2;
        else if (t == 3) m *= std::abs(1.0f - w2);
        mag = std::pow(m, (float)stages) * (1.0f + res * 0.15f);
    }
    else if (modelIdx == 8)
    {
        // All-Pass Phaser V1.5.4: exact closed-form ZDF + stagger for Warm/Wide
        static constexpr float kStaggerOct[16] = {
            -0.18f,  0.11f, -0.05f,  0.20f,
            -0.14f,  0.04f, -0.22f,  0.15f,
            -0.09f,  0.18f, -0.02f,  0.12f,
            -0.19f,  0.07f, -0.11f,  0.22f
        };
        const int stages = (slopeIdx == 0) ? 2 : (slopeIdx == 1) ? 4 : (slopeIdx == 2) ? 8 : 16;
        const bool useStagger = (t == 2 || t == 3);
        float totalPhi = 0.0f;
        for (int k = 0; k < stages; ++k)
        {
            const float sfc = useStagger
                ? juce::jlimit(20.0f, 20000.0f, freqLimit * std::pow(2.0f, kStaggerOct[k]))
                : freqLimit;
            totalPhi += -2.0f * std::atan(freq / sfc);
        }
        float fb = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, 0.95f);
        if (t == 1 || t == 3) fb = -fb;
        const float c_ap = std::cos(totalPhi);
        const float s_ap = std::sin(totalPhi);
        const float den2 = (1.0f - fb * c_ap) * (1.0f - fb * c_ap) + (fb * s_ap) * (fb * s_ap);
        const float rya = (c_ap - fb) / den2;
        const float iya = s_ap / den2;
        const float ro = 0.5f * (1.0f + rya);
        const float io = 0.5f * iya;
        mag = std::sqrt(ro * ro + io * io);
    }
    else if (modelIdx == 10)
    {
        // FDN Reverb V1.5.5: 8 delay lines + SR-invariant damping LP response
        static constexpr float base_ms_tab[4] = { 20.0f, 60.0f, 120.0f, 30.0f };
        static constexpr float damp_hz_tab[4] = { 6500.0f, 3800.0f, 1800.0f, 11000.0f };
        const int pidx = juce::jlimit(0, 3, slopeIdx);
        const float base_ms_vis = base_ms_tab[pidx];
        const float damp_hz = damp_hz_tab[pidx];

        const float d_svf = 1.0f / 1.2f;
        const float den_svf = std::sqrt(std::pow(1.0f - w2, 2.0f) + std::pow(w_norm * d_svf, 2.0f));

        float svf_mag;
        if (t == 0)      svf_mag = 1.0f / den_svf;
        else if (t == 1) svf_mag = (w_norm * d_svf) / den_svf;
        else if (t == 2) svf_mag = w2 / den_svf;
        else             svf_mag = 1.0f;

        const float fb_fdn = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, 0.98f);
        const float baseD = base_ms_vis / 1000.0f;
        const std::complex<float> hLp = 1.0f / std::complex<float>(1.0f, freq / damp_hz);
        float fdn_mag = 0.0f;
        for (int line = 0; line < TptFilterState::kFdnLines; ++line)
        {
            const float wD = 2.0f * juce::MathConstants<float>::pi * freq * (baseD * TptFilterState::fdnDelayRatios[line]);
            const std::complex<float> zD(std::cos(wD), -std::sin(wD));
            fdn_mag += 1.0f / std::max(0.02f, std::abs(std::complex<float>(1.0f, 0.0f) - fb_fdn * hLp * zD));
        }
        fdn_mag *= 0.125f;

        mag = svf_mag * (0.6f + fdn_mag * 0.4f);
    }
    else if (modelIdx == 11)
    {
        // Phase Shift / Disperser: true all-pass magnitude is strictly flat 0 dB.
        // Stage dispersion positions are drawn as guide ticks on the 0 dB line.
        mag = 1.0f;
    }
    else if (modelIdx >= 17 && modelIdx <= 20)
    {
        const int order = (slopeIdx == 0) ? 2 : (slopeIdx == 1) ? 4 : (slopeIdx == 2) ? 8 : 16;
        const int sections = order / 2;
        const float rClamped = juce::jlimit(0.1f, 10.0f, res);
        const float rippleDb = juce::jmap(rClamped, 0.1f, 10.0f, 0.1f, 3.0f);
        const float eps = std::sqrt(std::pow(10.0f, rippleDb / 10.0f) - 1.0f);
        const float xi_ell = juce::jmap(rClamped, 0.1f, 10.0f, 0.35f, 0.90f);

        float mag_total = 1.0f;
        for (int k = 0; k < sections; ++k)
        {
            const int pIdx = (sections - 1) - k;
            const float theta = juce::MathConstants<float>::pi * (2.0f * (float)pIdx + 1.0f) / (2.0f * (float)order);
            float stage_q = 0.707f;
            float freqScale = 1.0f;

            if (modelIdx == 17)
            {
                const float qButter = 1.0f / (2.0f * std::sin(theta));
                const float qBoost = juce::jmap(rClamped, 0.1f, 10.0f, 1.0f, 2.2f);
                stage_q = std::clamp(qButter * qBoost, 0.5f, 12.0f);
            }
            else if (modelIdx == 18)
            {
                const float a = (1.0f / (float)order) * std::asinh(1.0f / eps);
                const float rp = -std::sinh(a) * std::sin(theta);
                const float ip = std::cosh(a) * std::cos(theta);
                const float wn2 = rp * rp + ip * ip;
                freqScale = std::sqrt(wn2);
                stage_q = std::clamp(freqScale / (-2.0f * rp), 0.5f, 18.0f);
            }
            else if (modelIdx == 19)
            {
                float bw = 1.0f, bq = 0.577350f;
                BesselTable::get(order, k, bw, bq);
                const float qButter = 1.0f / (2.0f * std::sin(theta));
                const float morph = juce::jmap(rClamped, 0.1f, 10.0f, 0.0f, 1.0f);
                freqScale = bw * (1.0f - morph) + morph;
                stage_q = std::clamp(bq * (1.0f - morph) + qButter * morph, 0.5f, 12.0f);
            }
            else if (modelIdx == 20)
            {
                const float a = (1.0f / (float)order) * std::asinh(1.0f / (eps * 0.5f));
                const float rp = -std::sinh(a) * std::sin(theta);
                const float ip = std::cosh(a) * std::cos(theta);
                const float wn2 = rp * rp + ip * ip;
                freqScale = std::sqrt(wn2);
                stage_q = std::clamp((freqScale / (-2.0f * rp)) * 1.15f, 0.5f, 18.0f);
            }

            const float fp_k = juce::jlimit(20.0f, 20000.0f, freqLimit * freqScale);
            const float sw = freq / fp_k;
            const float sw2 = sw * sw;
            const float sd = 1.0f / stage_q;
            const float den = std::sqrt(std::pow(1.0f - sw2, 2.0f) + std::pow(sw * sd, 2.0f));
            float m = 1.0f / den;

            if (modelIdx == 20)
            {
                const float cosTh = std::max(0.08f, std::cos(theta));
                if (t == 2)
                {
                    const float fz = juce::jlimit(20.0f, 20000.0f, freqLimit * xi_ell * cosTh);
                    const float a = fz / fp_k;
                    m = std::abs(sw2 - a * a) / den;
                }
                else if (t == 1)
                {
                    m = (sw * sd) / den;
                }
                else if (t == 3)
                {
                    m = std::abs(1.0f - sw2) / den;
                }
                else
                {
                    const float fz = juce::jlimit(20.0f, 20000.0f, freqLimit / (xi_ell * cosTh));
                    const float a = fp_k / fz;
                    m = std::abs(1.0f - a * a * sw2) / den;
                }
            }
            else
            {
                if (t == 1)      m *= (sw * sd); // unity-peak BP (M17..19)
                else if (t == 2) m *= sw2;
                else if (t == 3) m *= std::abs(1.0f - sw2);
            }
            mag_total *= m;
        }
        mag = mag_total;
    }
    else if (modelIdx == 21)
    {
        if (t == 2)
        {
            mag = 1.0f; // VCA mode passes flat spectrum
        }
        else
        {
            const float env = juce::jlimit(0.0f, 1.0f, std::log10(std::max(20.0f, fc) / 20.0f) / 3.0f);
            const float q = 0.55f + 0.40f * env;
            const float d = 1.0f / q;
            const float w_lpg = freq / freqLimit;
            mag = 1.0f / std::sqrt(std::pow(1.0f - w_lpg * w_lpg, 2.0f) + std::pow(w_lpg * d, 2.0f));
        }
    }
    else if (modelIdx == 22)
    {
        // Modal Resonator V1.5.9: unity-peak BP + Nyquist fade-out
        const float sr = (sn.sampleRate > 1000.0f) ? sn.sampleRate : 48000.0f;
        const float nyqFadeStart = sr * 0.38f;
        const float nyqLimit = sr * 0.45f;
        const float inharmonicity = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 1.0f, 2.5f);
        static constexpr float qBaseVis[3] = { 5.0f, 15.0f, 50.0f };
        const float qBase = qBaseVis[juce::jlimit(0, 2, slopeIdx)];

        float mag_sum = 0.0f;
        for (int b = 0; b < 8; ++b)
        {
            const float rawFreq = fc * std::pow((float)(b + 1), inharmonicity);
            if (rawFreq >= nyqLimit) continue;
            const float fade = (rawFreq > nyqFadeStart)
                ? (nyqLimit - rawFreq) / (nyqLimit - nyqFadeStart) : 1.0f;
            const float sw = freq / std::max(20.0f, rawFreq);
            const float q = std::max(0.5f, qBase / std::sqrt((float)(b + 1)));
            const float d = 1.0f / q;
            mag_sum += ((sw * d) / std::sqrt(std::pow(1.0f - sw * sw, 2.0f) + std::pow(sw * d, 2.0f)))
                * (1.0f / std::sqrt((float)(b + 1))) * fade;
        }
        mag = mag_sum;
    }
    else if (modelIdx == 24)
    {
        // Bode Freq Shifter V1.6.0: smooth Gaussian peak + 0 Hz deadzone snap
        const float logMin_bode = std::log10(20.0f);
        const float logMax_bode = std::log10(20000.0f);
        const float logCenter_bode = (logMin_bode + logMax_bode) * 0.5f;
        const float logFc_bode = std::log10(juce::jlimit(20.0f, 20000.0f, fc));
        float norm_bode = (logFc_bode < logCenter_bode)
            ? (logFc_bode - logCenter_bode) / (logCenter_bode - logMin_bode)
            : (logFc_bode - logCenter_bode) / (logMax_bode - logCenter_bode);
        if (std::abs(norm_bode) < 0.005f)
            norm_bode = 0.0f;
        const float shiftHz = norm_bode * 1000.0f;
        const float signedShift = (t == 1) ? -shiftHz : shiftHz;
        const float shiftedPos = juce::jlimit(20.0f, 20000.0f, 1000.0f + signedShift);
        const float d = freq - shiftedPos;
        mag = 1.0f + 5.0f * std::exp(-(d * d) / (2.0f * 60.0f * 60.0f));
    }
    else if (modelIdx == 25)
    {
        // Z-Plane 2D Morph V1.6.0: shared ZPlaneMaps + log-domain bilinear interp
        const float x_zp = juce::jlimit(0.0f, 1.0f,
            juce::jmap(std::log10(std::max(20.0f, fc)), std::log10(20.0f), std::log10(20000.0f), 0.0f, 1.0f));
        const float y_zp = juce::jlimit(0.0f, 1.0f, juce::jmap(res, 0.1f, 10.0f, 0.0f, 1.0f));
        const int mapIdx = juce::jlimit(0, 3, slopeIdx);

        const float wA = (1.0f - x_zp) * (1.0f - y_zp);
        const float wB = x_zp * (1.0f - y_zp);
        const float wC = (1.0f - x_zp) * y_zp;
        const float wD = x_zp * y_zp;

        float mag_accum = (t == 0 || t == 2) ? 1.0f : 0.0f;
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
            const float sfc = std::exp(logFc);
            const float sq = std::max(0.5f, std::exp(logQ));
            const float sw = freq / juce::jlimit(20.0f, 20000.0f, sfc);
            const float sw2 = sw * sw;
            const float d = 1.0f / sq;
            const float den = std::sqrt(std::pow(1.0f - sw2, 2.0f) + std::pow(sw * d, 2.0f));

            if (t == 0)      mag_accum *= (1.0f / den);
            else if (t == 1) mag_accum += (sw * d) / den;
            else if (t == 2) mag_accum *= (sw2 / den);
            else             mag_accum += std::abs(1.0f - sw2) / den;
        }
        if (t == 1 || t == 3) mag_accum /= 7.0f;
        mag = mag_accum;
    }
    else if (modelIdx == 26)
    {
        // Phased Array V1.6.0: Type 0=Blend, 1=Wide, 2=Wet, 3=WideWet
        const int stages_pa = (slopeIdx == 0) ? 2 : (slopeIdx == 1) ? 4 : (slopeIdx == 2) ? 8 : 16;
        const float phi_pa = -2.0f * std::atan(w_norm);
        const float totalPhase = (float)stages_pa * phi_pa;
        const float depth = juce::jmap(juce::jlimit(0.1f, 10.0f, res), 0.1f, 10.0f, 0.0f, 0.55f);
        const bool isWet = (t == 2 || t == 3);
        if (!isWet) mag = (1.0f + depth) * std::abs(std::cos(totalPhase * 0.5f));
        else        mag = 2.0f * std::abs(std::sin(totalPhase * 0.5f)) * (1.0f + depth);
    }
    else if (modelIdx == 27)
    {
        // Nyquist AA V1.6.1: bilinear-warped Butterworth brickwall (Clean/Warm/Bright)
        const float sr = (sn.sampleRate > 1000.0f) ? sn.sampleRate : 48000.0f;
        const float safeFc = juce::jlimit(20.0f, sr * 0.45f, fc);
        const float gFc = std::tan(juce::MathConstants<float>::pi * safeFc / sr);
        const float wAa = std::tan(juce::MathConstants<float>::pi * std::min(freq, sr * 0.495f) / sr)
            / std::max(1.0e-6f, gFc);
        const float wAa2 = wAa * wAa;
        const int aa_stages = (slopeIdx == 0) ? 2 : (slopeIdx == 1) ? 4 : (slopeIdx == 2) ? 6 : 8;
        const int order = aa_stages * 2;
        const float resNorm = juce::jlimit(0.0f, 1.0f, (res - 0.1f) * (1.0f / 9.9f));
        const float qRes = std::pow(resNorm, 1.4f);

        float prod = 1.0f;
        for (int k = 0; k < aa_stages; ++k)
        {
            const int pIdx = (aa_stages - 1) - k;
            const float theta = juce::MathConstants<float>::pi
                * (2.0f * static_cast<float>(pIdx) + 1.0f) / (2.0f * static_cast<float>(order));
            float q = 1.0f / (2.0f * std::sin(theta));
            if (k == aa_stages - 1)
            {
                if (t == 0)      q *= (1.0f + 3.2f * qRes);
                else if (t == 1) q *= (1.0f + 2.2f * qRes);
                else             q *= (1.18f + 3.8f * qRes);
                q = std::min(24.0f, q);
            }
            else if (t == 2 && k == aa_stages - 2)
            {
                q = std::min(18.0f, q * (1.08f + 1.0f * qRes));
            }
            const float d = 1.0f / q;
            prod *= 1.0f / std::sqrt(std::pow(1.0f - wAa2, 2.0f) + std::pow(wAa * d, 2.0f));
        }
        mag = prod;
    }

    // 全モデル共通の上限クランプ（+80dB 相当）
    return std::min(mag, 10000.0f);
}

// ==========================================================================
// グリッド
// ==========================================================================
void FilterVisualizer::drawGrid(juce::Graphics& g, juce::Rectangle<float> r) const
{
    // ---- 周波数（縦線）----
    static constexpr float freqs[] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f,
                                       2000.0f, 5000.0f, 10000.0f };
    static const char* const freqLabels[] = { "50", "100", "200", "500", "1k",
                                              "2k", "5k", "10k" };

    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::plain)));

    for (int i = 0; i < 8; ++i)
    {
        const float x = freqToX(freqs[i], r);
        g.setColour(QMColors::grid);
        g.drawVerticalLine((int)x, r.getY(), r.getBottom());

        g.setColour(QMColors::textDim.withAlpha(0.55f));
        g.drawText(freqLabels[i], (int)x + 3, (int)r.getBottom() - 12, 34, 11,
                   juce::Justification::left, false);
    }

    // ---- dB（横線）----
    static constexpr float dbLines[] = { 48.0f, 24.0f, 12.0f, -12.0f, -24.0f,
                                         -48.0f, -72.0f };
    for (float db : dbLines)
    {
        const float y = dbToY(db, r);
        g.setColour(QMColors::grid);
        g.drawHorizontalLine((int)y, r.getX(), r.getRight());
        g.setColour(QMColors::textDim.withAlpha(0.45f));
        g.drawText(juce::String((int)db), (int)r.getX() + 3, (int)y - 11, 34, 10,
                   juce::Justification::left, false);
    }

    // ---- 0dB は少し強調 ----
    const float y0 = dbToY(0.0f, r);
    g.setColour(QMColors::text.withAlpha(0.20f));
    g.drawHorizontalLine((int)y0, r.getX(), r.getRight());
    g.setColour(QMColors::textDim.withAlpha(0.85f));
    g.drawText("0dB", (int)r.getX() + 3, (int)y0 - 11, 34, 10, juce::Justification::left, false);
}

// ==========================================================================
// 凡例（有効なフィルターと、いまのモーフ比率）
// ==========================================================================
void FilterVisualizer::drawLegend(juce::Graphics& g, juce::Rectangle<float> r) const
{
    int shown = 0;
    for (const auto& s : snap) if (s.enabled) ++shown;
    if (shown == 0) return;

    const float itemW = 80.0f;
    float x = r.getRight() - itemW * (float)shown;
    const float y = r.getY() + 1.0f;

    // 見出し
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
    g.setColour(QMColors::textDim.withAlpha(0.7f));
    g.drawText("MORPH MIX", (int)x - 74, (int)y, 68, 12,
               juce::Justification::centredRight, false);

    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));

    for (int i = 0; i < 4; ++i)
    {
        const auto& s = snap[(size_t)i];
        if (!s.enabled) continue;

        const auto col = QMColors::filterColour(i);
        const float wgt = juce::jlimit(0.0f, 1.0f, s.weight);

        // 色チップ + 名前
        g.setColour(col.withAlpha(0.35f + 0.65f * wgt));
        g.fillRoundedRectangle(x, y + 2.0f, 3.0f, 8.0f, 1.5f);
        g.drawText(juce::String(kSuffix[i]), (int)x + 6, (int)y, 10, 12,
                   juce::Justification::left, false);

        // 比率バー
        const float bx = x + 18.0f;
        const float bw = 34.0f;
        g.setColour(QMColors::text.withAlpha(0.09f));
        g.fillRoundedRectangle(bx, y + 4.0f, bw, 4.0f, 2.0f);
        g.setColour(col.withAlpha(0.9f));
        g.fillRoundedRectangle(bx, y + 4.0f, juce::jmax(1.5f, bw * wgt), 4.0f, 2.0f);

        // 比率の数値
        g.setColour(QMColors::textDim.withAlpha(0.55f + 0.45f * wgt));
        g.drawText(juce::String(juce::roundToInt(wgt * 100.0f)) + "%",
                   (int)bx + (int)bw + 3, (int)y, 24, 12,
                   juce::Justification::left, false);

        x += itemW;
    }
}

// ==========================================================================
// paint
// ==========================================================================
void FilterVisualizer::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    if (bounds.getWidth() < 60.0f || bounds.getHeight() < 60.0f) return;

    // ---- 背景カード ----
    g.setColour(QMColors::well);
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(QMColors::panelLine.withAlpha(0.5f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 8.0f, 1.0f);

    // ---- プロット領域 ----
    auto plot = bounds.reduced(12.0f, 12.0f);
    plot.removeFromTop(12.0f);       // 凡例のぶん
    plot.removeFromBottom(4.0f);

    drawGrid(g, plot);

    // ---- 応答の計算 ----
    readSnapshots();

    const int numPts = juce::jlimit(64, kMaxPoints, (int)plot.getWidth() + 1);
    const float lastIdx = (float)(numPts - 1);

    for (int px = 0; px < numPts; ++px)
    {
        const float tt = (float)px / lastIdx;
        const float freq = kFreqMin * std::pow(1000.0f, tt);

        float sum = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float m = magnitudeFor(freq, snap[(size_t)i]);
            mag[(size_t)i][(size_t)px] = m;
            sum += m * snap[(size_t)i].weight;
        }
        magSum[(size_t)px] = sum;
    }

    // ---- 移動平均で滑らかにする ----
    constexpr int kSmoothR = 1;
    auto smoothInto = [this, numPts](std::array<float, kMaxPoints>& buf)
    {
        for (int px = 0; px < numPts; ++px)
        {
            float acc = 0.0f;
            int cnt = 0;
            const int lo = juce::jmax(0, px - kSmoothR);
            const int hi = juce::jmin(numPts - 1, px + kSmoothR);
            for (int k = lo; k <= hi; ++k) { acc += buf[(size_t)k]; ++cnt; }
            smoothBuf[(size_t)px] = (cnt > 0) ? acc / (float)cnt : 0.0f;
        }
        for (int px = 0; px < numPts; ++px)
            buf[(size_t)px] = smoothBuf[(size_t)px];
    };

    for (int i = 0; i < 4; ++i)
        if (snap[(size_t)i].enabled) smoothInto(mag[(size_t)i]);
    smoothInto(magSum);

    // ---- パスを構築（clear() は確保済みメモリを保持する）----
    auto buildPath = [&](juce::Path& path, const std::array<float, kMaxPoints>& buf)
    {
        path.clear();
        path.preallocateSpace(numPts * 3 + 8);
        for (int px = 0; px < numPts; ++px)
        {
            const float db = 20.0f * std::log10(buf[(size_t)px] + 1.0e-5f);
            const float x = plot.getX() + (float)px / lastIdx * plot.getWidth();
            const float y = dbToY(db, plot);
            if (px == 0) path.startNewSubPath(x, y);
            else         path.lineTo(x, y);
        }
    };

    const bool anyEnabled = std::any_of(snap.begin(), snap.end(),
                                        [](const Snapshot& s) { return s.enabled; });

    if (!anyEnabled)
    {
        g.setColour(QMColors::textDim.withAlpha(0.55f));
        g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        g.drawText("ALL FILTERS BYPASSED", plot, juce::Justification::centred, false);
        drawLegend(g, bounds.reduced(12.0f, 8.0f));
        return;
    }

    buildPath(sumPath, magSum);

    // ======================================================================
    // 1) 合成カーブの下をグラデーションで塗る
    //    塗りの色は「いま鳴っているフィルターの色をモーフ比率で混ぜた色」。
    //    どのフィルターが主役かが、カーブを読まなくても色で分かる。
    // ======================================================================
    {
        fillPath.clear();
        fillPath.preallocateSpace(numPts * 3 + 16);
        fillPath.addPath(sumPath);
        fillPath.lineTo(plot.getRight(), plot.getBottom());
        fillPath.lineTo(plot.getX(), plot.getBottom());
        fillPath.closeSubPath();

        g.saveState();
        g.reduceClipRegion(plot.getSmallestIntegerContainer());

        if (soloIdx >= 0)
        {
            // ---- Solo 表示 ----
            // 対象フィルター固有の色で、通常より濃く・階調を増やして塗る。
            // 上端を明るく、下へ向けて 3 段階で抜くことで
            // カーブの「面」がはっきり浮かび上がる。
            const auto col = QMColors::filterColour(soloIdx);

            juce::ColourGradient grad(col.withAlpha(QMColors::isLight ? 0.36f : 0.62f), plot.getX(), plot.getY(),
                                      col.withAlpha(0.0f), plot.getX(), plot.getBottom(), false);
            grad.addColour(0.28, col.withAlpha(QMColors::isLight ? 0.20f : 0.34f));
            grad.addColour(0.62, col.withAlpha(QMColors::isLight ? 0.08f : 0.14f));

            g.setGradientFill(grad);
            g.fillPath(fillPath);

            // カーブの稜線を同色で強調して、塗りと線を一体に見せる
            g.setColour(col.withAlpha(0.95f));
            g.strokePath(sumPath, juce::PathStrokeType(2.6f,
                juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            const auto blend = blendedMorphColour();

            juce::ColourGradient grad(blend.withAlpha(QMColors::isLight ? 0.22f : 0.30f), plot.getX(), plot.getY(),
                                      blend.withAlpha(0.0f), plot.getX(), plot.getBottom(), false);
            grad.addColour(0.6, blend.withAlpha(0.07f));

            g.setGradientFill(grad);
            g.fillPath(fillPath);
        }

        g.restoreState();
    }

    // ======================================================================
    // 2) 個別カーブ
    //    地図の道路と同じ「ケーシング」方式：まず背景色で少し太く描き、
    //    その上に本体色を重ねる。線が交差しても手前／奥がはっきり分かれる。
    //    モーフ比率の小さい順に描くので、主役のカーブが必ず一番上に来る。
    // ======================================================================
    {
        std::array<int, 4> order{ 0, 1, 2, 3 };
        std::sort(order.begin(), order.end(), [this](int a, int b)
        {
            return snap[(size_t)a].weight < snap[(size_t)b].weight;
        });

        for (int k = 0; k < 4; ++k)
        {
            const int i = order[(size_t)k];
            const auto& s = snap[(size_t)i];
            if (!s.enabled) continue;

            buildPath(curvePath[(size_t)i], mag[(size_t)i]);

            const auto col = QMColors::filterColour(i);
            const float w = juce::jlimit(0.0f, 1.0f, s.weight);

            // ケーシング（背景色で縁取り）
            g.setColour(QMColors::well.withAlpha(0.70f));
            g.strokePath(curvePath[(size_t)i], juce::PathStrokeType(3.4f,
                juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // 本体（比率が高いほど濃く・太く）
            g.setColour(col.withAlpha(0.34f + 0.61f * w));
            g.strokePath(curvePath[(size_t)i], juce::PathStrokeType(1.3f + 1.0f * w,
                juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // ======================================================================
    // 3) 合成カーブ（主役）
    //    こちらもケーシングを敷いてから明るい線を重ねる。
    // ======================================================================
    // Solo 中は主線もそのフィルターの色にする。白のままだと
    // せっかく色で塗った面の上を白線が横切って印象が濁るため。
    const juce::Colour sumLine = (soloIdx >= 0)
        ? (QMColors::isLight ? QMColors::filterColour(soloIdx).darker(0.25f)
                             : QMColors::filterColour(soloIdx).brighter(0.35f))
        : QMColors::text;

    g.setColour(QMColors::well.withAlpha(0.85f));
    g.strokePath(sumPath, juce::PathStrokeType(6.0f,
        juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(sumLine.withAlpha(0.20f));
    g.strokePath(sumPath, juce::PathStrokeType(5.0f,
        juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(sumLine);
    g.strokePath(sumPath, juce::PathStrokeType(2.2f,
        juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // ======================================================================
    // 4) カットオフ位置マーカー
    //    縦線は薄く、下端の三角＋文字だけをはっきり描く。
    //    LFO が掛かっていると三角がそのまま動くので、変調量が一目で分かる。
    // ======================================================================
    drawCutoffMarkers(g, plot);

    // Honest dispersion guide ticks on the 0 dB line for Model 11 (flat-magnitude all-pass)
    {
        static constexpr float randOffsets[16] = {
             0.000f,  0.618f, -0.382f,  0.854f,
            -0.146f,  0.472f, -0.764f,  0.236f,
             0.944f, -0.528f,  0.090f, -0.910f,
             0.708f, -0.292f,  0.562f, -0.438f
        };
        const float y0 = dbToY(0.0f, plot);
        for (int i = 0; i < 4; ++i)
        {
            const auto& sn = snap[(size_t)i];
            if (!sn.enabled || sn.model != 11) continue;
            const auto col = QMColors::filterColour(i).withAlpha(0.35f + 0.55f * juce::jlimit(0.0f, 1.0f, sn.weight));
            g.setColour(col);
            const int stages = (sn.slope == 0) ? 2 : (sn.slope == 1) ? 4 : (sn.slope == 2) ? 8 : 16;
            const float spreadNorm = juce::jlimit(0.0f, 1.0f, juce::jmap(sn.res, 0.1f, 10.0f, 0.0f, 1.0f));
            const float spreadOct = spreadNorm * 1.6f;
            const float tickH = juce::jmap(spreadNorm, 0.0f, 1.0f, 16.0f, 7.0f);
            for (int k = 0; k < stages; ++k)
            {
                float sfc = sn.cutoff;
                switch (sn.type)
                {
                    case 0:
                    {
                        const float off = (stages > 1) ? (static_cast<float>(k) / static_cast<float>(stages - 1)) * 2.0f - 1.0f : 0.0f;
                        sfc = sn.cutoff + off * sn.cutoff * spreadNorm * 0.65f;
                        break;
                    }
                    case 1:
                    {
                        const float off = (stages > 1) ? (static_cast<float>(k) / static_cast<float>(stages - 1)) * 2.0f - 1.0f : 0.0f;
                        sfc = sn.cutoff * std::pow(2.0f, off * spreadOct);
                        break;
                    }
                    case 2:
                    {
                        const float sign = ((k & 1) == 0) ? 1.0f : -1.0f;
                        const float magK = (stages > 1) ? static_cast<float>((k / 2) + 1) / static_cast<float>((stages + 1) / 2) : 0.0f;
                        sfc = sn.cutoff * std::pow(2.0f, sign * magK * spreadOct);
                        break;
                    }
                    default:
                        sfc = sn.cutoff * std::pow(2.0f, randOffsets[k % 16] * spreadOct);
                        break;
                }
                const float tx = freqToX(juce::jlimit(kFreqMin, kFreqMax, sfc), plot);
                g.drawLine(tx, y0 - tickH, tx, y0 + tickH, 1.25f);
            }
        }
    }

    drawLegend(g, bounds.reduced(12.0f, 8.0f));
}

// ==========================================================================
// モーフ比率で混ぜたフィルター色（塗りに使う）
// ==========================================================================
juce::Colour FilterVisualizer::blendedMorphColour() const
{
    float r = 0.0f, gr = 0.0f, b = 0.0f, wsum = 0.0f;

    for (int i = 0; i < 4; ++i)
    {
        const auto& s = snap[(size_t)i];
        if (!s.enabled) continue;

        const float w = juce::jmax(0.02f, juce::jlimit(0.0f, 1.0f, s.weight));
        const auto c = QMColors::filterColour(i);
        r += c.getFloatRed() * w;
        gr += c.getFloatGreen() * w;
        b += c.getFloatBlue() * w;
        wsum += w;
    }

    if (wsum < 1.0e-4f) return QMColors::accentMorph;

    return juce::Colour::fromFloatRGBA(juce::jlimit(0.0f, 1.0f, r / wsum),
                                       juce::jlimit(0.0f, 1.0f, gr / wsum),
                                       juce::jlimit(0.0f, 1.0f, b / wsum), 1.0f);
}

// ==========================================================================
// カットオフ位置マーカー
// ==========================================================================
void FilterVisualizer::drawCutoffMarkers(juce::Graphics& g, juce::Rectangle<float> r) const
{
    g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));

    for (int i = 0; i < 4; ++i)
    {
        const auto& s = snap[(size_t)i];
        if (!s.enabled) continue;

        const auto col = QMColors::filterColour(i);
        const float w = juce::jlimit(0.0f, 1.0f, s.weight);
        const float cx = juce::jlimit(r.getX() + 6.0f, r.getRight() - 6.0f, freqToX(s.cutoff, r));

        // 縦のガイド（かなり薄く）
        g.setColour(col.withAlpha(0.05f + 0.13f * w));
        g.drawVerticalLine((int)cx, r.getY() + 5.0f, r.getBottom());

        // 上端の三角マーカー（周波数目盛りと重ならないよう上に置く）
        juce::Path tri;
        tri.addTriangle(cx - 4.5f, r.getY(), cx + 4.5f, r.getY(), cx, r.getY() + 6.0f);
        g.setColour(QMColors::well);
        g.fillPath(tri);
        g.setColour(col.withAlpha(0.45f + 0.55f * w));
        g.fillPath(tri);

        // フィルター名（主役級のときだけ。常時出すと上端がうるさくなる）
        if (w > 0.18f)
        {
            g.setColour(col.withAlpha(0.35f + 0.65f * w));
            g.drawText(kSuffix[i], (int)cx - 8, (int)r.getY() + 7, 16, 11,
                       juce::Justification::centred, false);
        }
    }
}
