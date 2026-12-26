// ==========================================
// TptFilter.h
// ==========================================
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>

// 状態変数（カテゴリファイルと共有）
#include "TptFilterState.h"

// カテゴリ実装
#include "TptFilter/SVF/TptFilter_SVF.h"
#include "TptFilter/Ladder/TptFilter_Ladder.h"
#include "TptFilter/AnalogEmulation/TptFilter_AnalogEmulation.h"
#include "TptFilter/DigitalPrecision/TptFilter_DigitalPrecision.h"
#include "TptFilter/Spectral/TptFilter_Spectral.h"
#include "TptFilter/Experimental/TptFilter_Experimental.h"

class TptFilter
{
public:
    TptFilter();
    ~TptFilter() = default;

    void prepare(double newSampleRate, int samplesPerBlock, int numChannels);
    void reset();

    void setModel(int newModel);
    void setCutoff(float newCutoff);
    void setResonance(float newResonance);
    void setType(int newType);
    void setSlope(int slopeIndex);

    void  process(juce::AudioBuffer<float>& buffer);

    // Oversampling API
    void  setOsMode(int mode);
    void  setForcedOsFactor(int factor);
    int   getOsLatencySamples() const;
    float getExactOsLatencySamples() const;
    int   getOsLatencySamplesForFactor(int factor) const;
    static int getAutoOsFactor(int modelIdx) noexcept;

private:
    // ===== DSP 状態（カテゴリファイルが参照）=====
    TptFilterState state;

    int   maxChannels = 2;
    float targetCutoff = 1000.0f;
    float targetRes = 0.707f;
    float lastCutoff = -1.0f;
    float lastRes = 0.707f;

    // ===== Oversampling =====
    // prepare() で 2x / 4x の両方を整数レイテンシモードで事前生成しておき、
    // 切り替えはポインタ選択のみ（オーディオコールバック内での確保なし）。
    std::unique_ptr<juce::dsp::Oversampling<float>> os2x;   // factor 1 (2x)
    std::unique_ptr<juce::dsp::Oversampling<float>> os4x;   // factor 2 (4x)
    int  currentOsFactor = 0;      // 0 = 1x / 1 = 2x / 2 = 4x
    int  osMode = 0;
    bool osFactorForced = false;

    /** 現在の OS ファクターに対応するオーバーサンプラー（無効時は nullptr）。 */
    juce::dsp::Oversampling<float>* activeOversampler() const noexcept
    {
        switch (currentOsFactor)
        {
        case 1:  return os2x.get();
        case 2:  return os4x.get();
        default: return nullptr;
        }
    }

    /** OS ファクターを切り替える（確保を伴わない）。 */
    void selectOsFactor(int newFactor);

    // ===== 内部メソッド =====
    float processSample(int channel, float x);
    void  updateCoefficients();

    // ===== SR 依存タイムコンスタント係数の更新 =====
    // AGC (rmsCoef / agcCoef) と MS-20 DC ブロッカー (ms20DcAlpha) は
    // processSample() の内部で使われるため、オーバーサンプリング有効時は
    // 「OS 後のレート」を基準に計算しなければ時定数がずれる。
    // lastCoeffRate によるガードで、レートが実際に変化したときだけ
    // std::exp() を再計算する（ブロック毎の無駄な超越関数呼び出しを回避）。
    // 動的確保・ロック・システムコールを含まないためオーディオスレッドから呼んで安全。
    void   updateRateDependentCoeffs(double effectiveRate);
    double lastCoeffRate = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TptFilter)
};