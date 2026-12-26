// ==========================================
// PluginProcessor.h
// ==========================================
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>     // FastMathApproximations 等のために必須
#include <juce_events/juce_events.h> // juce::Timer（レイテンシ通知用）を明示的に取り込む
#include "DSP/TptFilter.h"
#include "DSP/LfoEngine.h"
#include "DSP/Lfo5Engine.h"
#include "DSP/MorphEngine.h"
#include "DSP/MasterLimiter.h"
#include <vector>
#include <array>
#include <atomic>

// juce::Timer は「OS 切替によるレイテンシ変化をホストへ通知する」ためだけに使う。
// setLatencySamples() は updateHostDisplay() を伴いオーディオスレッドから
// 呼べないため、processBlock 側はアトミックに値を置くだけにして、
// 実際の通知をメッセージスレッド（タイマー）から行う。
class QuadMorphFilterAudioProcessor : public juce::AudioProcessor,
                                      private juce::Timer
{
public:
    QuadMorphFilterAudioProcessor();
    ~QuadMorphFilterAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;
    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::Point<float>   getLfoPos(int index)  const { return lfoEngine.getPosition(index); }
    std::array<float, 4> getLfoMod4(int index) const { return lfoEngine.getMod4(index); }

    // ===== 【V1.1.0 追加】UI の変調インジケータ用アクセサ =====
    // いずれもブロック毎に更新される表示用の値。UI タイマーから読む。

    /** LFO5 (Dry/Wet 変調) の現在出力 [0,1]。Min/Max 適用後の値。 */
    float getLfo5Output() const { return lfo5Engine.getOutput(); }

    /** LFO4 によるレート変調係数（1.0 = 変調なし）。 */
    float getLfo4RateMod() const { return lfoEngine.getRateModulation(); }

    /** LFO index (0=LFO1, 1=LFO2, 2=LFO3) が LFO4 のアサイン先か。 */
    bool isRateModulated(int index) const { return lfoEngine.isRateModulated(index); }

    /** LFO index (1=LFO2, 2=LFO3) の Spread 変調が有効か。 */
    bool isLfoSpreadActive(int index) const { return lfoEngine.isSpreadActive(index); }

    /** その LFO が実際に走っているレート [Hz]（Sync / Free / LFO4 変調込み）。 */
    float getEffectiveLfoRate(int index) const { return lfoEngine.getEffectiveRate(index); }

    /** Sync モードで実際に鳴っている刻みに最も近い音符インデックス（-1 = 変調なし）。 */
    int getEffectiveSyncIndex(int index) const { return lfoEngine.getEffectiveSyncIndex(index); }

    /** V2.0.0 Master Limiter / Clipper の直近ブロック最大 GR [dB] (0 以下)。 */
    float getLimiterGrDb() const noexcept { return masterLimiter.getBlockGainReductionDb(); }

    /** Limiter の現在レイテンシ [samples]。 */
    int getLimiterLatencySamples() const noexcept { return lastLimiterLatency.load(std::memory_order_relaxed); }

    /** Oversampling の現在レイテンシ [samples]。 */
    int getOsLatencySamples() const noexcept { return lastOsLatency.load(std::memory_order_relaxed); }

    // ===== Recording データセッター =====
    void setLfoRecordingData(int index, const std::array<juce::Point<float>, 2048>& buffer, int len)
    {
        lfoEngine.setRecordingData(index, buffer, len);
    }

    // ===== Recording 完了後フェーズリセット =====
    void resetLfoPhase(int index)
    {
        lfoEngine.resetPhase(index);
    }

    juce::AudioProcessorValueTreeState apvts;

    // ==================================================================
    // 【V1.1.0 追加】APVTS のステートに載せる付随情報
    //
    // これらは apvts.state のプロパティとして持つ。copyState() が
    // プロパティごとコピーするので、DAW 保存にもプリセット .xml にも
    // 自動的に含まれ、エディタを閉じて開き直しても失われない。
    //
    // 旧実装はプリセット名をエディタ（Content）のメンバに持っていたため、
    // ウィンドウを閉じて開くだけで "Init" に戻ってしまっていた。
    // ==================================================================
    juce::String getPresetName() const
    {
        return apvts.state.getProperty("presetName", "Init").toString();
    }
    void setPresetName(const juce::String& n)
    {
        apvts.state.setProperty("presetName", n, nullptr);
    }

    /** 現在の Factory プリセット番号（-1 = Factory 由来ではない）。
        ヘッダーの ◀ ▶ で順送りするために保持する。 */
    int getPresetIndex() const
    {
        return (int)apvts.state.getProperty("presetIndex", -1);
    }
    void setPresetIndex(int i)
    {
        apvts.state.setProperty("presetIndex", i, nullptr);
    }

    /** エディタの表示倍率（%）。リサイズした大きさを次回も再現する。 */
    int getEditorScalePercent() const
    {
        return juce::jlimit(70, 160, (int)apvts.state.getProperty("editorScale", 100));
    }
    void setEditorScalePercent(int pct)
    {
        apvts.state.setProperty("editorScale", juce::jlimit(70, 160, pct), nullptr);
    }

    // ===== 【V1.1.0 追加】Solo =====
    // -1 = Solo なし / 0..3 = そのフィルターだけを鳴らす（排他）。
    // 一時的なモニタリング機能なので APVTS には入れない。
    //   ・保存/復元されない（プロジェクトを開き直すと必ず解除される）
    //   ・オートメーション対象にならない
    //   ・パラメータ数が増えないので既存プリセットとの互換も保たれる
    // UI スレッドが書き、オーディオスレッドが読むだけなので atomic で足りる。
    std::atomic<int> soloFilter { -1 };

    std::array<juce::Point<float>, 2048> recBuffer[3];
    std::atomic<int>   recLength[3]{ 0 };
    std::atomic<bool>  isWaitingForRecord[3]{ false };
    std::atomic<bool>  isRecordingDrag[3]{ false };
    std::atomic<float> currentRecX[3]{ 0.5f };
    std::atomic<float> currentRecY[3]{ 0.5f };

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // =====================================================================
    // 【V1.1.0 追加】パラメータポインタキャッシュ
    //
    // 旧実装は processBlock() 内で apvts.getRawParameterValue("cutoff" + s)
    // のように juce::String を連結して ID を組み立てていた。
    // juce::String は SSO を持たず常にヒープ確保するため、この連結だけで
    // 1 ブロック当たり 28 回の malloc がオーディオスレッド上で発生していた
    // （CLAUDE.md §1「動的メモリ確保の禁止」「ブロッキング・ロックの禁止」違反）。
    // さらに getRawParameterValue() 自体が文字列キー検索であり、
    // サンプルループ内から呼ぶと 48kHz で毎秒 19 万回の検索になっていた。
    //
    // 対策: 生ポインタ（std::atomic<float>*）をコンストラクタで一度だけ解決し
    // キャッシュする。APVTS が保持する atomic の寿命はプロセッサと同じなので
    // ポインタは無効化されない。processBlock() 側は load() するだけになる。
    // =====================================================================
    struct FilterParamPtrs
    {
        std::atomic<float>* cutoff    = nullptr;
        std::atomic<float>* res       = nullptr;
        std::atomic<float>* model     = nullptr;
        std::atomic<float>* type      = nullptr;
        std::atomic<float>* slope     = nullptr;
        std::atomic<float>* enable    = nullptr;
        std::atomic<float>* lfoCutSrc = nullptr;
        std::atomic<float>* lfoResSrc = nullptr;
    };

    struct GlobalParamPtrs
    {
        std::atomic<float>* posX             = nullptr;
        std::atomic<float>* posY             = nullptr;
        std::atomic<float>* morphBlend       = nullptr;
        std::atomic<float>* cutoffAlgo       = nullptr;
        std::atomic<float>* xyDepth          = nullptr;
        std::atomic<float>* osMode           = nullptr;
        std::atomic<float>* dryWet           = nullptr;
        std::atomic<float>* masterGain       = nullptr;
        std::atomic<float>* limiterCeiling   = nullptr;
        std::atomic<float>* limiterEnabled   = nullptr;
        std::atomic<float>* limiterMode      = nullptr;
        std::atomic<float>* limiterLookahead = nullptr;
        std::atomic<float>* limiterTruePeak  = nullptr;
        std::atomic<float>* limiterLink      = nullptr;
        std::atomic<float>* limiterRelease   = nullptr;
        std::atomic<float>* limiterAutoRel   = nullptr;
        std::atomic<float>* limiterDrive     = nullptr;
        std::atomic<float>* limiterKnee      = nullptr;
        std::atomic<float>* lfo1en           = nullptr;
        std::atomic<float>* lfo1wave         = nullptr;
        std::atomic<float>* lfo2en           = nullptr;
        std::atomic<float>* lfo2wave         = nullptr;
        std::atomic<float>* lfo3en           = nullptr;
        std::atomic<float>* lfo3wave         = nullptr;
        std::atomic<float>* lfo5en           = nullptr;
        std::atomic<float>* envFollowEn      = nullptr;
        std::atomic<float>* envFollowAttack  = nullptr;
        std::atomic<float>* envFollowRelease = nullptr;
        std::atomic<float>* envFollowDepth   = nullptr;
        std::atomic<float>* envFollowInvert  = nullptr;
    };

    void cacheParameterPointers();
    int  computeAlignedOsFactor(int osMode, bool enA, bool enB, bool enC, bool enD,
                                int modelA, int modelB, int modelC, int modelD) const noexcept;
    void applyDryDelay(int numChannels, int numSamples, int delaySamples) noexcept;

    std::array<FilterParamPtrs, 4> fp;                  // A / B / C / D
    GlobalParamPtrs                gp;
    juce::RangedAudioParameter*    cutoffAParam = nullptr;  // 正規化空間アクセス用

    LfoEngine lfoEngine;
    Lfo5Engine lfo5Engine;

    // ===== 【V1.1.0 削除】FilterA_SVF_SIMD svfQuad =====
    //   全 4 インスタンスが常時 disabled であり、出力は直後の TptFilter 処理に
    //   必ず上書きされていた（実質デッドコード）ためメンバごと除去。
    //   ソースファイルは Source/DSP/FilterA_SVF_SIMD.* に温存してあるが、
    //   V1.1.0 で CMakeLists のビルド対象からも外した（無駄なコンパイルの削減）。
    //   再利用する際は CMakeLists への追加も忘れないこと。

    // 全 28 モデル（Model 0 の Clean SVF を含む）を TptFilter が処理する
    TptFilter filterA, filterB, filterC, filterD;

    std::array<juce::AudioBuffer<float>, 4> filterBuffers;
    juce::AudioBuffer<float> dryBuffer;

    // 整数サンプル遅延バッファ（OS レイテンシ分だけ dryBuffer を整列）
    std::array<std::vector<float>, 2> dryDelayBuf;
    int dryDelayMask = 0;
    int dryDelayWriteIdx = 0;

    // V2.0.0 Hybrid ADAA1 Clipper + True-Peak Lookahead Stereo Limiter
    MasterLimiter masterLimiter;
    std::atomic<int> lastOsLatency { 0 };
    std::atomic<int> lastLimiterLatency { 0 };

    // ===== Ableton Live フェイルセーフ用 =====
    double expectedSampleRate = 0.0;

    // ===== 【V1.1.0 追加】レイテンシ変化のホスト通知 =====
    // 旧実装は prepareToPlay() でしか setLatencySamples() を呼んでおらず、
    // OS Quality を切り替えたり（Auto 時に）モデルを変えたりして
    // オーバーサンプリング量が変わってもホストへ伝わらず、
    // 遅延補正（PDC）がずれたままになっていた。
    //
    // processBlock は pendingLatencySamples に値を置くだけ（ロックなし）。
    // timerCallback がメッセージスレッドで差分を検出して通知する。
    void timerCallback() override;

    std::atomic<int> pendingLatencySamples { 0 };
    int              reportedLatencySamples = -1;   // メッセージスレッドからのみ触る

    // ==================================================================
    // パラメータスムージング
    //
    // 【V1.1.0 修正】旧実装は
    //     x += jlimit(-step, +step, target - x);   step = 1/(0.05*SR)
    // という「線形スルーリミッタ」だった。これには 2 つ問題があった。
    //
    //  (1) 折れ線なので値の傾きが不連続。到達した瞬間に微小なカドが残り、
    //      ゲイン系に掛けると弱いクリックとして聞こえる。
    //  (2) 変化速度に上限があるため、速い制御信号に追従できない。
    //      特に LFO5 (Dry/Wet) は 50ms かけないと全振幅を移動できず、
    //      レートを上げるほど振幅が潰れて波形も三角に化けていた。
    //
    // 現在は 1 極の指数スムーザ（時定数 5ms）に統一している。
    //     x += smoothCoef * (target - x)
    // 傾きが連続で、追従速度に上限がないため上記どちらも起きない。
    // 係数は prepareToPlay で SR から算出する。
    float smoothCoef = 0.0f;                   // = 1 - exp(-1/(τ·SR))、τ = 5ms

    float lastDryWet = 0.5f;                   // 0.0-1.0 range（dB domain ではない）
    float lastMasterGainLinear = 1.0f;         // linear scale（dB→linear 変換済み）
    float lastCeilingLinear = 0.977f;          // linear scale
    float lastMorphX = 0.5f;                   // Morph X スムージング
    float lastMorphY = 0.5f;                   // Morph Y スムージング
    float lastLfo5Mod = 0.5f;                  // LFO5 modulation スムージング（P4）

    // ===== 【V1.1.0 追加】モーフ重みのスムージング =====
    // wMix はこれまで一切スムージングされておらず、ブロック境界で 4 本の
    // ミックスゲインが階段状に飛んでいた。LFO1 を有効にすると morph 座標が
    // 毎ブロック動くため、48kHz / 128 サンプルなら毎秒 375 回の不連続となり
    // ジッパーノイズとして聞こえる。
    // （LFO1 が無効なときは lastMorphX/Y の平滑値を使うため目立たなかった）
    // 4 本の重みそれぞれを同じ指数スムーザに通して連続化する。
    std::array<float, 4> lastWMix { 0.5f, 0.5f, 0.5f, 0.5f };

    // ===== Envelope Follower =====
    float envFollowEnvelopeValue = 0.0f;  // Attack/Release で平滑化された入力レベル
    double envFollowerSampleRate = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(QuadMorphFilterAudioProcessor)
};