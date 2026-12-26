# QuadMorphFilter 検証レポート

MITOSIS の開発・検証方式に準拠し、実測ログ（`verification/`）および生の数値を記録する。基準は実装前に固定し、結果に合わせて緩めない。

---

## V1.5.1（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

> 旧記録メモ: 初回 Issue #1〜#8 適用検証は `V1.1.1` で実施後、ユーザー指定によりバージョン系列を `V1.5.1`（以降 `1.5.2` / `1.5.3` …）へ統一した。

### 変更対象
- **案 J-2**: JUCE `8.0.12`（旧キャッシュ）から **`C:/JUCE`（JUCE `9.0.4`）** へ正式移行。
- **MITOSIS パイプライン導入**: `VERSION` 単一バージョンソース、`Source/BuildVersion.h.in`、`build.ps1`、`Tools/static_scan.py`、`Tests/QuadMorphFilterTests.cpp`、`/W4` 警告有効化、`CMakeLists.txt` の二重記述・未使用 `xsimd` 削除。
- **GitHub Issue #1〜#8 の推奨修正を適用**:
  - **#1**: 未使用 `juce::SmoothedValue`（`cutoff` / `resonance`）を削除し、`smoothedDigitalCutoff` / `targetCutoff` / `targetRes` へ統一（Model 4 SRR 追従＋`reset()` 時の旧値巻き戻りを解消）。
  - **#2**: 未使用 `TptFilter::getMagnitudeForFrequency()`（300 行）を削除し、`FilterVisualizer::magnitudeFor()` に一本化。
  - **#3**: Model 26 (Phased Array) の交互フィードバック（偶数段 `+fb` / 奇数段 `-fb`）をループ外係数計算＋安定上限 `0.55` で接続（`pa_out_prev[16][2]` 追加）。
  - **#4**: Model 10 (FDN Reverb) 出力タップを `(m0+m1+m2+m3)*0.25f`（`= 0.5*d_out[0]`）から `(d_out[0]+d_out[1]+d_out[2]+d_out[3])*0.25f` へ修正。
  - **#5**: Model 24 (Bode Shifter) を Niemitalo 2 次 APF `H(z) = (a^2 - z^-2)/(1 - a^2 z^-2)`＋A 系列 1 サンプル遅延へ修正し、Type 0 (Up) = `A*cos + B*sin`（`+shiftHz`）、Type 1 (Down) = `A*cos - B*sin`（`-shiftHz`）へ符号統一。
  - **#6**: `fdnBuffer` を `prepare()` 時の動的確保（`hostSR * 4` の Cave `120 ms * 1.911` を収容する最小 2 の冪乗）へ変更。`sizeof(TptFilterState)` を `3,148,736 B` → **`1,052,088 B`**（−66.6%）へ削減。
  - **#7**: `dpCoeffs` / `zplaneCoeffs` を `std::array<BiquadCoeffs, 8/7>` へ置換し、`updateCoeffs` 内の `resize()` を完全排除。
  - **#8**: `os2x` / `os4x` を `useIntegerLatency = true` で生成し、`PluginProcessor` で有効／Solo フィルター中の最大 OS ファクターへ全 4 フィルターを統一＋`dryBuffer` を事前確保リングバッファで同一整数サンプル遅延整列。
- **安全な付随整理**: `#include <xsimd/xsimd.hpp>`・`#include <iostream>`・`scalerDiode`・`diodeAdaaPrevInput`・`diodeAdaaPrevLp`・`diodeSat`・`st_fc` dead store・編集痕コメントを削除。Formant コメントおよび `README.md`（JUCE 9.0.4 / Model 16 / `FilterA_SVF_SIMD`）・`CLAUDE.md` を更新。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### Before / After 検証結果（`QuadMorphFilterTests`）
生ログ: `verification/baseline_v110.txt` → `verification/v111_tests.txt`（最終 `EXIT=0`, `failures=0`）。

| テスト項目 | 基準 | V1.1.0（修正前） | V1.1.1（修正後） | 合否 |
|---|---|---|---|---|
| `sizeof(TptFilterState)` | — | `3,148,736` B (3.00 MiB) | **`1,052,088` B (1.00 MiB)** | −66.6% |
| `G1_SNAPSHOT_28_MODELS` | 全 28 有限 | all 28 finite | all 28 finite (`changed_vs_base=27`※) | **PASS** |
| `G2_MULTISR_28X4` (44.1–192 kHz) | 0/112 bad | `bad=0/112` | `bad=0/112` | **PASS** |
| `T1_ISSUE1_MODEL4_CUTOFF_TRACKING` | `ratio > 10.0 && h600 > 0.05` | （旧コードは 1000 Hz 固定） | `h600=1.514e-01, h6k=3.542e-05, ratio=4.274e+03` (+72.6 dB) | **PASS** |
| `T2_ISSUE2_VISUALIZER_MAG_FINITE` | 0/168 bad | `bad=0/168` | `bad=0/168`（`getMagnitudeForFrequency` 削除済み） | **PASS** |
| `T3_ISSUE3_MODEL26_RES_FEEDBACK` | 安定・減衰・有意差 | `fb` 未使用（bit-identical） | `directDiff(0.1,5)=6.038e-02`, `(5,10)=2.161e-01`, `minDiff=(1.055e-01, 1.115e-01)`, `worstTail=9.488e-04`, `stable=1` | **PASS** |
| `T4_ISSUE4_MODEL10_FOUR_ARRIVALS` | 全 4 ライン `> 1e-4` | `(1.524e-01, 1.648e-06, 3.325e-07, 1.551e-07)` | **`(4.294e-02, 1.991e-02, 9.286e-03, 5.039e-03)`** | **PASS** |
| `T5_ISSUE5_MODEL24_SSB_REJECTION` | Up/Down とも `>= 40 dB` | `Up=5.01 dB, Down=5.03 dB` | **`Up(1200/800)=51.70 dB, Down(800/1200)=41.65 dB`** | **PASS** |
| `T6_ISSUE6_FDN_192K_4X_OS` | 全 4 ライン `> 1e-5` | `(3.059e-19, 4.643e-19, 4.249e-19, 5.789e-19)` | **`(3.499e-02, 1.215e-02, 6.337e-03, 3.287e-03)`** | **PASS** |
| `T7_ISSUE7_ZERO_AUDIO_ALLOC` | `allocs == 0` | `allocs=0` | `allocs=0` | **PASS** |
| `T8_ISSUE8_OS_LATENCY_ALIGN` | `exactInt=1`, `|peakA-peakB|<=2`, `dw50Spikes==1` | `lat=(0/3/4) exactInt=0` | **`lat=(0/4/6) exactInt=1 peakA=17 peakB=17 peakDW50=16 dw50Spikes=1`** | **PASS** |
| `P1_PROCESSOR_MULTISR_STATE` | 4/4 SR 正常 | `4/4 SR ok` | `4/4 SR ok` | **PASS** |

※ `G1` で 27 モデルが `[CHANGED]` になった主因は、#1 修正により `TptFilter::reset()` が旧 `resonance.getCurrentValue()`（0.707 固定）ではなく要求値 `targetRes`（テストでは `3.0`）を初期値に使うようになったため（Model 21 のみ Res 非依存の fast attack のため `dBase=0.000000`）。

### 備考
- `T1` 初回実行時はテスト条件を `Q=0.1`（過減衰）で設定したため 450 Hz 振幅が `4.557e-02`（`ratio=410.5`）となった。合格基準は弱めず、テスト側の共振をフラット通過帯域 `Q=0.707` に変更して再検証し、`1.514e-01`（`ratio=4,274`）で PASS を確認した。
- `T8` の `procLat=0` はコンソールテスト内で `timerCallback()`（10 Hz）を回していないため。`prepareToPlay()` 後の初期値と `processBlock()` 内の実信号ピーク位置（`peakA=17, peakB=17, peakDW50=16`）は完全一致。
- 既存の未修正 `/W4` 警告：`Lfo5Engine.h(77)` `prevPhase` 未使用、`TptFilter.cpp(400)` / `PluginProcessor.cpp(417,556,557)` `double→float`、`PluginProcessor.cpp(662)` `model` 未使用（挙動影響なし）。
