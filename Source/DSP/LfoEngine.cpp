// ==========================================
// DSP/LfoEngine.cpp
// ==========================================
#include "LfoEngine.h"
#include <cmath>
#include <limits>

LfoEngine::LfoEngine()
{
    for (int i = 0; i < 3; ++i)
    {
        positions[i] = { 0.5f, 0.5f };
        mod4[i] = { 0.0f, 0.0f, 0.0f, 0.0f };
    }
}

void LfoEngine::prepare(double newSampleRate)
{
    sampleRate = newSampleRate;
}

// ==========================================
// cacheParams
// 全 LFO パラメータの生ポインタを一度だけ解決する。
// メッセージスレッド（AudioProcessor コンストラクタ）から呼ぶこと。
// ==========================================
void LfoEngine::cacheParams(juce::AudioProcessorValueTreeState& apvts)
{
    for (int i = 0; i < 3; ++i)
    {
        const juce::String id = "lfo" + juce::String(i + 1);
        auto& prm = lp[i];

        prm.en       = apvts.getRawParameterValue(id + "en");
        prm.wave     = apvts.getRawParameterValue(id + "wave");
        prm.step     = apvts.getRawParameterValue(id + "step");
        prm.sync     = apvts.getRawParameterValue(id + "sync");
        prm.minVal   = apvts.getRawParameterValue(id + "min");
        prm.maxVal   = apvts.getRawParameterValue(id + "max");
        prm.phase    = apvts.getRawParameterValue(id + "phase");
        prm.fade     = apvts.getRawParameterValue(id + "fade");
        prm.rateSync = apvts.getRawParameterValue(id + "rateSync");
        prm.rateFree = apvts.getRawParameterValue(id + "rateFree");
        prm.spread   = apvts.getRawParameterValue(id + "spread");

        jassert(prm.en != nullptr && prm.wave != nullptr && prm.step != nullptr
             && prm.sync != nullptr && prm.minVal != nullptr && prm.maxVal != nullptr
             && prm.phase != nullptr && prm.fade != nullptr
             && prm.rateSync != nullptr && prm.rateFree != nullptr && prm.spread != nullptr);
    }

    lp4.en       = apvts.getRawParameterValue("lfo4en");
    lp4.wave     = apvts.getRawParameterValue("lfo4wave");
    lp4.step     = apvts.getRawParameterValue("lfo4step");
    lp4.sync     = apvts.getRawParameterValue("lfo4sync");
    lp4.rateSync = apvts.getRawParameterValue("lfo4rateSync");
    lp4.rateFree = apvts.getRawParameterValue("lfo4rateFree");
    lp4.depth    = apvts.getRawParameterValue("lfo4depth");
    lp4.assignA  = apvts.getRawParameterValue("lfo4assignA");
    lp4.assignB  = apvts.getRawParameterValue("lfo4assignB");
    lp4.assignC  = apvts.getRawParameterValue("lfo4assignC");

    jassert(lp4.en != nullptr && lp4.wave != nullptr && lp4.step != nullptr
         && lp4.sync != nullptr && lp4.rateSync != nullptr && lp4.rateFree != nullptr
         && lp4.depth != nullptr && lp4.assignA != nullptr
         && lp4.assignB != nullptr && lp4.assignC != nullptr);

    paramsCached = true;
}

// ==========================================
// メイン処理: 3つのLFOを順番に処理
// ==========================================
void LfoEngine::process(float dt,
    double bpm,
    float baseX,
    float baseY,
    const RecordingContext& rec)
{
    // cacheParams() の呼び忘れを開発中に検出する。
    // Release ビルドでは jassert は消えるため、念のため早期リターンで保護する。
    jassert(paramsCached);
    if (!paramsCached)
        return;

    // ===== LFO4: Rate Modulation 処理 =====
    processLFO4(dt, bpm);

    // ===== LFO4 アサイン先チェック =====
    // アサイン先でない場合は lfo4RateModulation を無視（1.0 として動作）
    bool assignLFO1 = lp4.assignA->load() > 0.5f;
    bool assignLFO2 = lp4.assignB->load() > 0.5f;
    bool assignLFO3 = lp4.assignC->load() > 0.5f;

    for (int i = 0; i < 3; ++i)
    {
        // アサイン状態に応じて、処理前に lfo4RateModulation を設定
        bool isAssigned = (i == 0 && assignLFO1) || (i == 1 && assignLFO2) || (i == 2 && assignLFO3);
        lfo4RateModulationActive[i] = isAssigned;

        processSingleLfo(i, dt, bpm, baseX, baseY, rec);
    }
}

// ==========================================
// 1つのLFOを処理
// ==========================================
void LfoEngine::processSingleLfo(int i,
    float dt,
    double bpm,
    float baseX,
    float baseY,
    const RecordingContext& rec)
{
    // 【V1.1.0】旧実装の juce::String id = "lfo" + juce::String(i + 1); を廃止。
    // 以降は cacheParams() で解決済みのポインタを添字で引くだけ（確保ゼロ）。
    //
    // 変数名に注意: この関数の後半で位相を表すローカル変数 float p が使われているため、
    // パラメータ参照は p ではなく prm とすること（同名だと再定義エラーになる）。
    const auto& prm = lp[i];

    bool  enabled = prm.en->load() > 0.5f;
    int   wave = (int)prm.wave->load();
    bool  step = prm.step->load() > 0.5f;
    bool  sync = prm.sync->load() > 0.5f;
    float minVal = prm.minVal->load();
    float maxVal = prm.maxVal->load();

    // ===== Min > Max のとき逆方向動作 =====
    // Min=95%, Max=20% → LFO は高い側から低い側へ動く（逆方向）。
    // spread が負になることで方向情報を保持する。
    // 旧実装の std::min/max 正規化は廃止。
    float rangeStart = minVal;
    float spread     = maxVal - minVal;   // 負 = 逆方向

    bool isWait = rec.isWaiting[i].load(std::memory_order_acquire);
    bool isDrag = rec.isDragging[i].load(std::memory_order_acquire);

    if (!enabled)
    {
        positions[i] = { baseX, baseY };
        states[i].fadeEnv = 0.0f;  // 次に有効化されたときフェードを先頭から再開

        // 【V1.1.0 修正】spreadActive のクリア漏れ
        //   旧実装はここで早期 return しており spreadActive[i] が
        //   前回の値のまま取り残されていた。そのため Spread を効かせた状態で
        //   LFO を無効化すると、呼び出し側の isSpreadActive() が true を返し続け、
        //   更新の止まった mod4[i]（フリーズした古い値）が変調に使われていた。
        spreadActive[i] = false;
        effectiveRateHz[i] = 0.0f;
        effectiveSyncIdx[i] = -1;
        return;
    }

    // ===== Phase Offset + Fade-in パラメータ読み取り =====
    const float phaseOffsetDeg = prm.phase->load();
    const float fadeTime       = prm.fade->load();

    // ===== Fade-in エンベロープ更新 =====
    // isWait=true（Recording 録音待機中）はフェードを一時停止
    if (fadeTime < 0.001f)
        states[i].fadeEnv = 1.0f;           // フェード無効 → 即時フル
    else if (!isWait)
        states[i].fadeEnv = juce::jmin(1.0f, states[i].fadeEnv + dt / fadeTime);

    // ===== レート計算 =====
    // LFO4 Rate Modulation をアサイン先フラグに基づいて適用
    float rateModulation = lfo4RateModulationActive[i] ? lfo4RateModulation : 1.0f;
    float rate = (sync
        ? (1.0f / getSyncTime((int)prm.rateSync->load(), bpm))
        : prm.rateFree->load()) * rateModulation;

    // UI 表示用に最終レートを控える（Sync/Free と LFO4 変調をすべて含む）
    effectiveRateHz[i] = rate;

    // Sync モードでレート変調が掛かっているときだけ、実際の刻みに最も近い
    // 音符インデックスを求める。UI はこれを使ってコンボの「表示だけ」を
    // 動的に差し替える（パラメータを書き換えるとオートメーションと
    // 保存内容が壊れるため、選択そのものには触れない）。
    // 探索は 21 候補だけで、変調中のブロックにしか走らない。
    if (sync && lfo4RateModulationActive[i] && rateModulation != 1.0f && rate > 1.0e-6f)
    {
        const float targetPeriod = 1.0f / rate;
        int   best = (int)prm.rateSync->load();
        float bestErr = std::numeric_limits<float>::max();

        for (int k = 0; k < 22; ++k) // 0..21 covers up to 1/32T
        {
            const float err = std::abs(getSyncTime(k, bpm) - targetPeriod);
            if (err < bestErr) { bestErr = err; best = k; }
        }
        effectiveSyncIdx[i] = best;
    }
    else
    {
        effectiveSyncIdx[i] = -1;
    }

    float actualDt = rate * dt;

    // ===== フェーズ更新 =====
    if (!isWait)
    {
        states[i].phase += juce::MathConstants<float>::twoPi * actualDt;

        if (states[i].phase >= juce::MathConstants<float>::twoPi)
        {
            states[i].phase -= juce::MathConstants<float>::twoPi;

            states[i].currentRandom = states[i].nextRandom;
            states[i].nextRandom = { states[i].rng.nextBool() ? 1.0f : 0.0f,
                                        states[i].rng.nextBool() ? 1.0f : 0.0f };

            states[i].currentRand1 = states[i].nextRand1;
            for (int f = 0; f < 4; ++f)
                states[i].nextRand1[f] = states[i].rng.nextFloat();

            states[i].smoothNx = states[i].tNextNx;
            states[i].smoothNy = states[i].tNextNy;
            states[i].tNextNx = states[i].rng.nextFloat();
            states[i].tNextNy = states[i].rng.nextFloat();
        }
    }

    // ===== Phase Offset 適用 =====
    // 0°=変化なし, 180°=逆位相, 360°=一周（= 0° と同等）
    // fmod で [0, 2π] に正規化 → sin/cos/Recording/Billiard 以外の全波形に有効
    const float twoPi = juce::MathConstants<float>::twoPi;
    float p = std::fmod(states[i].phase + (phaseOffsetDeg / 360.0f) * twoPi, twoPi);
    if (p < 0.0f) p += twoPi;
    float t = p / twoPi;  // STEP/Smooth 両モードで t を計算 [0, 1]
    float W_x = 0.0f, W_y = 0.0f;

    // ===== 波形計算 (19種類) =====
    switch (wave)
    {
    case 0: // Sine (圓運動: X,Y が同位相で円を描く)
        // W_x = cos(p), W_y = sin(p) により、
        // (W_x, W_y) は2π周期で単位円を描く（マウス円運動と同じ軌跡）
        W_x = std::cos(p);
        W_y = std::sin(p);
        break;

    case 1: // SAW (X: 左→右の sawtooth, Y: 下→上の sawtooth, 位相無ズレ)
        W_x = 1.0f - (p / juce::MathConstants<float>::pi);
        W_y = 1.0f - (std::fmod(p, juce::MathConstants<float>::pi) / juce::MathConstants<float>::pi);
        // 注: Y の phase shift を削除し、X と Y が同期した sawtooth パターンに
        break;

    case 2: // Pulse (X: 左右 pulse, Y: 上下 pulse, 位相無ズレ)
        W_x = (p < juce::MathConstants<float>::pi) ? 1.0f : -1.0f;
        W_y = (std::fmod(p, juce::MathConstants<float>::pi) < juce::MathConstants<float>::pi * 0.5f) ? 1.0f : -1.0f;
        // 注: Y の phase shift を削除し、X と Y が同期した pulse パターンに
        break;

    case 3: // Random 1 (per-filter independent)
        // Wave==3 は後処理で mod4 に直接書き込む
        break;

    case 4: // Random 2 (linear interpolation)
        W_x = (states[i].currentRandom.x
            + (states[i].nextRandom.x - states[i].currentRandom.x) * t) * 2.0f - 1.0f;
        W_y = (states[i].currentRandom.y
            + (states[i].nextRandom.y - states[i].currentRandom.y) * t) * 2.0f - 1.0f;
        break;

    case 5: // Noise
        W_x = states[i].rng.nextFloat() * 2.0f - 1.0f;
        W_y = states[i].rng.nextFloat() * 2.0f - 1.0f;
        break;

    case 6: // Recording
        if (isWait) {
            // Recording 待機中: 現在のマウス位置またはラスト位置を表示
            if (isDrag) {
                W_x = rec.currentX[i].load() * 2.f - 1.f;
                W_y = rec.currentY[i].load() * 2.f - 1.f;
            }
            else {
                int len = rec.lengths[i].load();
                if (len > 0) {
                    W_x = rec.buffers[i][len - 1].x * 2.f - 1.f;
                    W_y = rec.buffers[i][len - 1].y * 2.f - 1.f;
                }
            }
        }
        else {
            // Recording 再生中
            // LfoEngine 内部の recordingData を使用（XYPadComponent から setRecordingData() で設定）
            int len = recordingLength[i];
            if (len > 0) {
                float exactIdx = t * len;
                int idx1 = (int)exactIdx % len;

                if (step) {
                    // Step モード: ピクセルそのまま（量子化）
                    W_x = recordingData[i][idx1].x * 2.f - 1.f;
                    W_y = recordingData[i][idx1].y * 2.f - 1.f;
                }
                else {
                    // Smooth モード: 事前平滑化済みデータ + 修正 Hermite 補間
                    // smoothedRecData は setRecordingData 時に3パス移動平均で作成済み。
                    // これにより折れ線パスのオーバーシュートを防ぎ、滑らかな軌道を実現する。
                    int idx0 = (idx1 - 1 + len) % len;
                    int idx2 = (idx1 + 1) % len;
                    int idx3 = (idx2 + 1) % len;
                    float frac = exactIdx - std::floor(exactIdx);

                    float interp_x = hermite(
                        smoothedRecData[i][idx0].x,
                        smoothedRecData[i][idx1].x,
                        smoothedRecData[i][idx2].x,
                        smoothedRecData[i][idx3].x,
                        frac);
                    float interp_y = hermite(
                        smoothedRecData[i][idx0].y,
                        smoothedRecData[i][idx1].y,
                        smoothedRecData[i][idx2].y,
                        smoothedRecData[i][idx3].y,
                        frac);

                    W_x = interp_x * 2.f - 1.f;
                    W_y = interp_y * 2.f - 1.f;
                }
            }
        }
        break;

    case 7: { // Smooth Noise
        float smT = t * t * (3.0f - 2.0f * t);
        W_x = (states[i].smoothNx
            + (states[i].tNextNx - states[i].smoothNx) * smT) * 2.f - 1.f;
        W_y = (states[i].smoothNy
            + (states[i].tNextNy - states[i].smoothNy) * smT) * 2.f - 1.f;
        break;
    }

    case 8: // Spirograph
        W_x = 0.5f * std::cos(p) + 0.5f * std::cos(5.2f * p);
        W_y = 0.5f * std::sin(p) - 0.5f * std::sin(5.2f * p);
        break;

    case 9: // Harmonic Swarm
        W_x = (std::sin(p) + std::sin(1.37f * p) + std::sin(2.11f * p)) / 3.0f;
        W_y = (std::cos(1.09f * p) + std::cos(1.73f * p) + std::cos(2.51f * p)) / 3.0f;
        break;

    case 10: { // 3D Torus Knot
        float r_knot = std::cos(2.0f * p) + 2.0f;
        W_x = r_knot * std::cos(3.0f * p) / 3.0f;
        W_y = r_knot * std::sin(3.0f * p) / 3.0f;
        break;
    }

    case 11: // Lissajous
        W_x = std::sin(p * 3.0f);
        W_y = std::sin(p * 4.0f);
        break;

    case 12: // Spiral
        W_x = t * std::cos(p * 5.0f);
        W_y = t * std::sin(p * 5.0f);
        break;

    case 13: // Star
        W_x = 0.6f * std::cos(p) + 0.4f * std::cos(1.5f * p);
        W_y = 0.6f * std::sin(p) - 0.4f * std::sin(1.5f * p);
        break;

    case 14: // Rose
        W_x = std::cos(2.5f * p) * std::cos(p);
        W_y = std::cos(2.5f * p) * std::sin(p);
        break;

    case 15: { // Lemniscate
        float scale = 2.0f / (3.0f - std::cos(2.0f * p));
        W_x = scale * std::cos(p);
        W_y = scale * std::sin(2.0f * p) / 2.0f;
        break;
    }

    case 16: // Billiard
        if (!isWait) {
            states[i].bilX += states[i].bilVx * actualDt * 1.5f;
            states[i].bilY += states[i].bilVy * actualDt * 1.5f;
            if (states[i].bilX > 1.0f || states[i].bilX < -1.0f) states[i].bilVx *= -1.0f;
            if (states[i].bilY > 1.0f || states[i].bilY < -1.0f) states[i].bilVy *= -1.0f;
        }
        W_x = states[i].bilX;
        W_y = states[i].bilY;
        break;

    case 17: { // Polygon
        float rP = std::cos(juce::MathConstants<float>::pi / 6.0f)
            / std::cos(std::fmod(p, juce::MathConstants<float>::pi / 3.0f)
                - juce::MathConstants<float>::pi / 6.0f);
        W_x = rP * std::cos(p);
        W_y = rP * std::sin(p);
        break;
    }

    case 18: { // Attractor Orbit
        float rO = 0.6f + 0.4f * std::sin(p * 7.0f);
        W_x = rO * std::cos(p);
        W_y = rO * std::sin(p);
        break;
    }

    default: break;
    }

    // ===== Fade-in 適用 =====
    // fadeEnv=0 → W=0（変調量ゼロ = Min/Max の中点で静止）
    // fadeEnv=1 → フル変調
    // Recording 再生を含む全波形に一律適用。isWait 中は fadeEnv が増えないため録音中は変調停止。
    W_x *= states[i].fadeEnv;
    W_y *= states[i].fadeEnv;

    // ===== Step モード =====
    if (step)
    {
        W_x = std::round(W_x * 4.0f) / 4.0f;
        W_y = std::round(W_y * 4.0f) / 4.0f;
    }

    // ===== Filter Phase Spread の計算 =====
    // 周期的な波形に対して、フィルター(A=0,B=1,C=2,D=3)ごとに
    // spread° ずつ位相をずらした値を mod4[i][f] に格納する。
    // 例: Spread=90°,Sine → A=sin(p), B=sin(p+90°), C=sin(p+180°), D=sin(p+270°)
    const float spreadDeg   = prm.spread->load();
    const float spreadRad   = spreadDeg * juce::MathConstants<float>::pi / 180.0f;
    // Spread が有効な周期波形 (ステートフル波形は除外)
    const bool  canSpread   = (spreadRad > 0.001f) &&
                              (wave == 0 || wave == 1 || wave == 2 ||
                               (wave >= 8 && wave <= 15) || wave == 17 || wave == 18);

    // ===== 出力への書き込み =====
    if (wave == 3) // Random 1: フィルターごとに独立したランダム値
    {
        spreadActive[i] = false;
        for (int f = 0; f < 4; ++f)
        {
            float raw = states[i].currentRand1[f]
                + (states[i].nextRand1[f] - states[i].currentRand1[f]) * t;
            float w = raw * 2.0f - 1.0f;
            if (step) w = std::round(w * 4.0f) / 4.0f;
            w *= states[i].fadeEnv;
            mod4[i][f] = juce::jlimit(0.0f, 1.0f, rangeStart + (w + 1.0f) / 2.0f * spread);
        }
        positions[i].x = mod4[i][0];
        positions[i].y = mod4[i][1];
    }
    else if (canSpread)
    {
        // Spread 有効: フィルター f ごとに位相を f*spreadRad ずらして評価
        spreadActive[i] = true;
        const float basePhaseFull = states[i].phase + (phaseOffsetDeg / 360.0f) * twoPi;
        for (int f = 0; f < 4; ++f)
        {
            float pf = std::fmod(basePhaseFull + f * spreadRad, twoPi);
            if (pf < 0.0f) pf += twoPi;
            float tf = pf / twoPi;
            float wf = evaluateWaveX(wave, pf, tf);
            wf *= states[i].fadeEnv;
            if (step) wf = std::round(wf * 4.0f) / 4.0f;
            mod4[i][f] = juce::jlimit(0.0f, 1.0f, rangeStart + (wf + 1.0f) / 2.0f * spread);
        }
        positions[i].x = mod4[i][0];  // メイン表示は F=0 (phase+0)
        positions[i].y = mod4[i][1];  // Y 表示は F=1 (phase+spread)
    }
    else
    {
        // Spread 無効 (通常モード)
        spreadActive[i] = false;
        positions[i].x = juce::jlimit(0.0f, 1.0f, rangeStart + (W_x + 1.0f) / 2.0f * spread);
        positions[i].y = juce::jlimit(0.0f, 1.0f, rangeStart + (W_y + 1.0f) / 2.0f * spread);
        for (int f = 0; f < 4; ++f)
            mod4[i][f] = positions[i].x;
    }
}

// ==========================================
// アクセサ
// ==========================================
juce::Point<float> LfoEngine::getPosition(int index) const
{
    jassert(index >= 0 && index < 3);
    return positions[index];
}

std::array<float, 4> LfoEngine::getMod4(int index) const
{
    jassert(index >= 0 && index < 3);
    return mod4[index];
}

// ==========================================
// ヘルパー: Filter Phase Spread 用 波形X軸値評価
// 周期的な数式波形を任意位相 p で評価して返す。
// ステートフル波形（Billiard, SmoothNoise, Recording 等）は Sine にフォールバック。
// ==========================================
float LfoEngine::evaluateWaveX(int wave, float p, float t)
{
    const float pi = juce::MathConstants<float>::pi;
    switch (wave)
    {
    case 0:  return std::cos(p);                                         // Sine (圓運動の X軸 = cos)
    case 1:  return 1.0f - (p / pi);                                    // SAW
    case 2:  return (std::fmod(p, pi) < pi * 0.5f) ? 1.0f : -1.0f;    // Pulse (修正版)
    case 8:  return 0.5f * std::cos(p) + 0.5f * std::cos(5.2f * p);   // Spirograph
    case 9:  return (std::sin(p) + std::sin(1.37f * p)                  // Harmonic Swarm
                  +  std::sin(2.11f * p)) / 3.0f;
    case 10: { float r = std::cos(2.0f * p) + 2.0f;                    // Torus Knot
               return r * std::cos(3.0f * p) / 3.0f; }
    case 11: return std::sin(p * 3.0f);                                 // Lissajous
    case 12: return t * std::cos(p * 5.0f);                             // Spiral
    case 13: return 0.6f * std::cos(p) + 0.4f * std::cos(1.5f * p);   // Star
    case 14: return std::cos(2.5f * p) * std::cos(p);                  // Rose
    case 15: { float sc = 2.0f / (3.0f - std::cos(2.0f * p));         // Lemniscate
               return sc * std::cos(p); }
    case 17: { float rP = std::cos(pi / 6.0f)                           // Polygon
                   / std::cos(std::fmod(p, pi / 3.0f) - pi / 6.0f);
               return rP * std::cos(p); }
    case 18: { float rO = 0.6f + 0.4f * std::sin(p * 7.0f);           // Attractor Orbit
               return rO * std::cos(p); }
    default: return std::sin(p);                                         // フォールバック
    }
}

// ==========================================
// ヘルパー: Hermite 補間（3次スプライン）
// ==========================================
float LfoEngine::hermite(float p0, float p1, float p2, float p3, float t)
{
    // 正しい Catmull-Rom スプライン
    // 区間 [p1, p2] を補間。p0, p3 はタンジェント計算用コンテキスト点。
    // タンジェント: p1 での傾き = 0.5*(p2-p0), p2 での傾き = 0.5*(p3-p1)
    // → セグメント間で C1 連続（速度連続）を保証、キンク無し。
    //
    // 旧実装の a0 = -0.5*mt³+mt²-0.5*mt は誤りで
    // 実際には 0.5t³-0.5t² (= a3 と同値) になっており、
    // p0 の影響が過小/過大になってセグメント境界で鋭いキンクが発生していた。
    float t2 = t * t;
    float t3 = t2 * t;

    float a0 = -0.5f * t3 + t2 - 0.5f * t;   // p0 の寄与（タンジェント用コンテキスト）
    float a1 =  1.5f * t3 - 2.5f * t2 + 1.0f; // p1（補間区間の始点）
    float a2 = -1.5f * t3 + 2.0f * t2 + 0.5f * t; // p2（補間区間の終点）
    float a3 =  0.5f * t3 - 0.5f * t2;        // p3 の寄与（タンジェント用コンテキスト）

    return a0 * p0 + a1 * p1 + a2 * p2 + a3 * p3;
}

// ==========================================
// ヘルパー: BPM同期時間計算
// ==========================================
float LfoEngine::getSyncTime(int selection, double bpm)
{
    // Guard against invalid/zero host BPM (prevents division by zero / inf rate)
    const double safeBpm = std::max(1.0, bpm);
    double beatLen = 60.0 / safeBpm;
    if (selection < 10) return (float)(beatLen * std::pow(2.0, 5 - selection));
    if (selection < 16) return (float)(beatLen * std::pow(2.0, 2 - (selection - 10)) * 1.5);
    return (float)(beatLen * std::pow(2.0, 2 - (selection - 16)) * (2.0 / 3.0));
}

// ==========================================
// LFO4 専用処理: Rate Modulation
// ==========================================
void LfoEngine::processLFO4(float dt, double bpm)
{
    // ===== パラメータ読み込み（キャッシュ済みポインタ）=====
    bool enabled = lp4.en->load() > 0.5f;

    if (!enabled)
    {
        lfo4RateModulation = 1.0f;  // 変調なし
        lfo4State.fadeEnv = 0.0f;
        return;
    }

    int   wave      = (int)lp4.wave->load();
    bool  step      = lp4.step->load() > 0.5f;
    bool  sync      = lp4.sync->load() > 0.5f;
    int   rateSync  = (int)lp4.rateSync->load();
    float rateFree  = lp4.rateFree->load();
    float depth     = lp4.depth->load();

    // ===== Rate計算 =====
    // sync モード: getSyncTime() は周期 [秒] を返すため 1/T でHz 換算してから位相を進める
    float rate = sync ? (1.0f / getSyncTime(rateSync, bpm)) : rateFree;

    // ===== 位相更新 =====
    const float twoPi = juce::MathConstants<float>::twoPi;
    const float actualDt = rate * dt;
    lfo4State.phase += twoPi * actualDt;
    while (lfo4State.phase >= twoPi)
    {
        lfo4State.phase -= twoPi;
        lfo4State.currentRandom = lfo4State.nextRandom;
        lfo4State.nextRandom = { lfo4State.rng.nextBool() ? 1.0f : 0.0f,
                                 lfo4State.rng.nextBool() ? 1.0f : 0.0f };
        lfo4State.currentRand1 = lfo4State.nextRand1;
        lfo4State.nextRand1[0] = lfo4State.rng.nextFloat();
        lfo4State.smoothNx = lfo4State.tNextNx;
        lfo4State.tNextNx = lfo4State.rng.nextFloat();
    }
    if (lfo4State.phase < 0.0f) lfo4State.phase += twoPi;

    // ===== Fade エンベロープ計算 =====
    lfo4State.fadeEnv = 1.0f;

    // ===== Wave計算（全選択可能波形に対応） =====
    float pX = lfo4State.phase;
    float tX = pX / twoPi;
    tX = tX - std::floor(tX);
    if (tX < 0.0f) tX += 1.0f;

    float waveX = 0.0f;
    switch (wave)
    {
        case 3: // Random 1
            waveX = (lfo4State.currentRand1[0]
                + (lfo4State.nextRand1[0] - lfo4State.currentRand1[0]) * tX) * 2.0f - 1.0f;
            break;
        case 4: // Random 2
            waveX = (lfo4State.currentRandom.x
                + (lfo4State.nextRandom.x - lfo4State.currentRandom.x) * tX) * 2.0f - 1.0f;
            break;
        case 5: // Noise
            waveX = lfo4State.rng.nextFloat() * 2.0f - 1.0f;
            break;
        case 7: // Smooth Noise
        {
            const float smT = tX * tX * (3.0f - 2.0f * tX);
            waveX = (lfo4State.smoothNx
                + (lfo4State.tNextNx - lfo4State.smoothNx) * smT) * 2.0f - 1.0f;
            break;
        }
        case 16: // Billiard
            lfo4State.bilX += lfo4State.bilVx * actualDt * 1.5f;
            if (lfo4State.bilX > 1.0f || lfo4State.bilX < -1.0f)
            {
                lfo4State.bilVx *= -1.0f;
                lfo4State.bilX = juce::jlimit(-1.0f, 1.0f, lfo4State.bilX);
            }
            waveX = lfo4State.bilX;
            break;
        default:
            waveX = evaluateWaveX(wave, pX, tX);
            break;
    }
    waveX *= lfo4State.fadeEnv;
    if (step) waveX = std::round(waveX * 4.0f) / 4.0f;

    // ===== Rate変調係数の計算 =====
    // waveX: [-1, 1]
    // depth: [0, 4] オクターブ
    // 例: waveX=1.0, depth=2 → lfo4RateModulation = 2^2 = 4倍
    // 例: waveX=-1.0, depth=2 → lfo4RateModulation = 2^(-2) = 0.25倍
    float modAmount = waveX * depth;
    lfo4RateModulation = std::pow(2.0f, modAmount);
}

