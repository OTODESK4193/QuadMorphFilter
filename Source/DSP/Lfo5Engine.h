#pragma once
// APVTS と juce::jlimit を直接使うため、juce_core だけでなく
// juce_audio_processors を明示的にインクルードする
// （従来は PluginProcessor.h 側のインクルード順に依存していた）。
#include <juce_audio_processors/juce_audio_processors.h>
#include "LfoEngine.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <atomic>

class Lfo5Engine
{
public:
    void prepare(double /*newSampleRate*/)
    {
        phase = 0.0f;
        output = 0.0f;
        currentRand = 0.5f;
        nextRand = 0.5f;
        currentRand2 = 0.5f;
        nextRand2 = 0.5f;
        smoothN = 0.5f;
        tNextN = 0.5f;
        bilX = 0.0f;
        bilVx = 1.3f;
    }

    // ===== パラメータポインタのキャッシュ =====
    // 【V1.1.0 追加】
    // 旧 process() は毎ブロック 8 回の getRawParameterValue（文字列キー検索）を
    // オーディオスレッドから呼んでいた。ポインタを一度だけ解決して保持する。
    // AudioProcessor のコンストラクタ（メッセージスレッド）から呼ぶこと。
    void cacheParams(juce::AudioProcessorValueTreeState& apvts)
    {
        prm.en       = apvts.getRawParameterValue("lfo5en");
        prm.sync     = apvts.getRawParameterValue("lfo5sync");
        prm.rateSync = apvts.getRawParameterValue("lfo5rateSync");
        prm.rateFree = apvts.getRawParameterValue("lfo5rateFree");
        prm.wave     = apvts.getRawParameterValue("lfo5wave");
        prm.step     = apvts.getRawParameterValue("lfo5step");
        prm.minVal   = apvts.getRawParameterValue("lfo5min");
        prm.maxVal   = apvts.getRawParameterValue("lfo5max");

        jassert(prm.en != nullptr && prm.sync != nullptr && prm.rateSync != nullptr
             && prm.rateFree != nullptr && prm.wave != nullptr && prm.step != nullptr
             && prm.minVal != nullptr && prm.maxVal != nullptr);

        paramsCached = true;
    }

    void process(float dt, float bpm)
    {
        jassert(paramsCached);
        if (!paramsCached)
        {
            output = 0.0f;
            return;
        }

        bool enabled = prm.en->load() > 0.5f;
        if (!enabled)
        {
            output = 0.0f;
            return;
        }

        // ===== Rate 計算 =====
        float rate = 0.0f;
        bool isSynced = prm.sync->load() > 0.5f;

        if (isSynced)
        {
            int syncIdx = (int)prm.rateSync->load();
            rate = computeSyncRate(syncIdx, bpm);
        }
        else
        {
            rate = prm.rateFree->load();
        }

        // ===== Phase アップデート =====
        const float actualDt = rate * dt;
        phase += actualDt;
        while (phase >= 1.0f)
        {
            phase -= 1.0f;
            currentRand = nextRand;
            nextRand = rng.nextFloat();
            currentRand2 = nextRand2;
            nextRand2 = rng.nextBool() ? 1.0f : 0.0f;
            smoothN = tNextN;
            tNextN = rng.nextFloat();
        }
        if (phase < 0.0f)
            phase = phase - std::floor(phase);

        // ===== Wave 形を計算（LFO1-4 と同じ 19 波形定義に統一）=====
        int waveType = (int)prm.wave->load();
        bool stepMode = prm.step->load() > 0.5f;

        float baseOutput = computeWave(phase, waveType, actualDt);

        // ===== Step Mode（選択波形の 4 段階量子化）=====
        if (stepMode)
            baseOutput = std::round(baseOutput * 4.0f) * 0.25f;

        // ===== Min/Max 範囲を適用 (0.0 ~ 1.0 の output を Min～Max 範囲にマップ) =====
        float minVal = prm.minVal->load() / 100.0f;
        float maxVal = prm.maxVal->load() / 100.0f;
        minVal = juce::jlimit(0.0f, 1.0f, minVal);
        maxVal = juce::jlimit(0.0f, 1.0f, maxVal);

        output = baseOutput * (maxVal - minVal) + minVal;
    }

    float getOutput() const { return output; }

private:
    // ===== パラメータポインタキャッシュ =====
    struct ParamPtrs
    {
        std::atomic<float>* en       = nullptr;
        std::atomic<float>* sync     = nullptr;
        std::atomic<float>* rateSync = nullptr;
        std::atomic<float>* rateFree = nullptr;
        std::atomic<float>* wave     = nullptr;
        std::atomic<float>* step     = nullptr;
        std::atomic<float>* minVal   = nullptr;
        std::atomic<float>* maxVal   = nullptr;
    };

    // 変数名に注意: computeWave / billiardNoise / smoothNoise が
    // 位相を表す引数 float p を取るため、メンバ名は p ではなく prm とする。
    ParamPtrs prm;
    bool      paramsCached = false;

    float phase = 0.0f;
    float output = 0.0f;
    juce::Random rng;
    float currentRand = 0.5f, nextRand = 0.5f;
    float currentRand2 = 0.5f, nextRand2 = 0.5f;
    float smoothN = 0.5f, tNextN = 0.5f;
    float bilX = 0.0f, bilVx = 1.3f;

    float computeSyncRate(int selection, float bpm)
    {
        const double safeBpm = std::max(1.0, static_cast<double>(bpm));
        double beatLen = 60.0 / safeBpm;
        float beatTime = 0.0f;

        if (selection < 10)
            beatTime = (float)(beatLen * std::pow(2.0, 5 - selection));
        else if (selection < 16)
            beatTime = (float)(beatLen * std::pow(2.0, 2 - (selection - 10)) * 1.5);
        else
            beatTime = (float)(beatLen * std::pow(2.0, 2 - (selection - 16)) * (2.0 / 3.0));

        return (beatTime > 0.0f) ? (1.0f / beatTime) : 1.0f;
    }

    float computeWave(float t, int waveType, float actualDt)
    {
        // t: 0.0 ~ 1.0, matches ModPanel::kWaveNames indices 0..18
        switch (waveType)
        {
            case 3: // Random 1 (linear per-cycle random)
                return juce::jlimit(0.0f, 1.0f, currentRand + (nextRand - currentRand) * t);

            case 4: // Random 2 (binary endpoints interpolated)
                return juce::jlimit(0.0f, 1.0f, currentRand2 + (nextRand2 - currentRand2) * t);

            case 5: // Noise
                return rng.nextFloat();

            case 6: // Recording (disabled in UI for LFO5)
                return 0.5f;

            case 7: // Smooth Noise (Hermite-interpolated random targets)
            {
                const float smT = t * t * (3.0f - 2.0f * t);
                return juce::jlimit(0.0f, 1.0f, smoothN + (tNextN - smoothN) * smT);
            }

            case 16: // Billiard
                bilX += bilVx * actualDt * 1.5f;
                if (bilX > 1.0f || bilX < -1.0f)
                {
                    bilVx *= -1.0f;
                    bilX = juce::jlimit(-1.0f, 1.0f, bilX);
                }
                return 0.5f + 0.5f * bilX;

            default: // Shared periodic waves: 0,1,2,8..15,17,18
            {
                const float p = t * juce::MathConstants<float>::twoPi;
                return juce::jlimit(0.0f, 1.0f, 0.5f + 0.5f * LfoEngine::evaluateWaveX(waveType, p, t));
            }
        }
    }
};
