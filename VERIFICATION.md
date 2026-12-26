# QuadMorphFilter 検証レポート

MITOSIS の開発・検証方式に準拠し、実測ログ（`verification/`）および生の数値を記録する。基準は実装前に固定し、結果に合わせて緩めない。

---

## V2.0.0（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **バージョン正式確定**：`VERSION` / `ConfigPanel.cpp` / `PluginEditor.cpp` / `README.md` を **`2.0.0`** へ更新。
- **デフォルトテーマ変更**：`PluginProcessor.cpp` の `colorTheme` 初期値を `6`（`Neon`）→ **`10`（`Ableton Light`）** へ変更し、`ColorPalette.h` の初期値も同期（起動時の暗転フラッシュ防止）。
- **プリセット拡充（224 種 / 11 カテゴリ）**：`FactoryPresets.cpp` に **`V2 Showcase` 24 種**（LFO1〜5 多彩波形・`1/32T`・Spread・Fade［秒単位 `0.3/0.4/0.6s`］・ENV Attack/Release/Invert・XY Depth・Hybrid リミッター活用、全 26 モデル横断）を追加し、重複・`ModelCapabilities` 不整合 0 件を確認（既存 200 種内の `lfo1fade=250` 等の既知値は互換維持）。
- **ModPanel UI 微修正**：`ENV FOLLOW` 行の `Attack` / `Release` ラベルが `140ms` 付近で重なるため **`Atk` / `Rel`** に統一（`Sprd` 表記と整合）。
- **スクリーンショット・マニュアル同期**：実バイナリ起動（新規デフォルト `Ableton Light` / `Glass Cathedral`）から `Source/Assets/{Main_Filter,Mod,Config,PRESET}.jpg`（`1000×700`）を差し替え、`Source/Assets/QuadMorphFilter_UserManual_{JP,EN}.md` を V2.0.0（AGPLv3 / JUCE 9.0.4 / 224 プリセット / 11 テーマ / MasterLimiter）へ同期。
- **README 全面改訂**：JUCE 9.0.4、全 28 フィルターモデル最新仕様、`MasterLimiter`、19 波形統一 LFO 1〜5＋ENV Attack/Release、11 テーマ（既定 `Ableton Light`）、224 プリセット、削除済み `FilterA_SVF_SIMD` 整理、信号フロー図・Changelog・ライセンス表記を更新。
- **CPU / RT 安全性最終チェック（全 `Source/DSP/`＋`PluginProcessor.cpp`）**：
  - オーディオスレッド上のヒープ確保：**0 件**（`createEditor` / `createPluginFilter` のみ）。
  - ロック・ミューテックス・ファイル I/O：**0 件**。
  - `juce::ScopedNoDenormals` を `processBlock()` 冒頭に適用済み。
  - `MasterLimiter`：NaN/Inf サニタイズ、ハードガード、事前確保循環デック（`O(1)` 償却）。
  - `processSample()` 内の超越関数（`pow/exp/log/tan/sinh/cosh/asinh`）：6 カテゴリ中 **5 ファイルで 0 件**（残存は Model 21 Vactrol LPG のサンプル毎エンベロープ連動 `pow`/`tan` のみ）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 2.0.0 -SkipCopy -BuildTests` および最終仕上げ後リビルド（`build.ps1 -NoBump -SkipCopy -BuildTests`）：**`BUILD_EXIT=0`**（ログ：[build_v200_final2.log](verification/build_v200_final2.log)）
- **プロジェクト内 `/W4` 警告：0 件**（MSVC STL 内部 `xutility(5604,5547)` のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.vst3`：`7,478,272 B` / `FileVersion=2.0.0`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,478,272 B` / `FileVersion=2.0.0`（`ROBOCOPY_EXIT=1`）

### Tracktion `pluginval` 検証（`D:\Tools\pluginval\pluginval.exe`）
- **Strictness Level 5**（最終 `7,478,272 B` ビルドで再実行）：**`SUCCESS`**（`PLUGINVAL_L5_EXIT=0`、ログ：`verification/v200_pluginval_l5.txt`）
- **Strictness Level 10**（224 プリセット反映ビルドで実行）：**`SUCCESS`**（`PLUGINVAL_L10_EXIT=0`、ログ：`verification/v200_pluginval_l10.txt`）
  - Audio processing / Non-releasing audio processing（44.1 / 48 / 96 kHz × 64〜1024）、Automation（sub-block 32）、Plugin state & restoration、Editor / Open editor whilst processing / Editor Automation、Background thread state / Parameter thread safety、Bus layout、**Fuzz parameters** すべて合格。

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- リンク完了（`7,424,000 B`、全 43 テスト）。V1.5.3〜V1.6.3 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.6.3（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象（MOD タブ改善・案 M-B）
- **`LfoEngine.{h,cpp}`**：
  - `evaluateWaveX()` を `public static` 化し、LFO1〜4・LFO5 の単一ソース化を実現。
  - `getSyncTime()` に `bpm` 安全ガード（`std::max(1.0, bpm)`）を追加。
  - `effectiveSyncIdx` の探索ループを `k < 21` から **`k < 22`** へ修正（末尾 `1/32T` 対応）。
  - `LFO4` の `processLFO4()` で `Random 1 / Random 2 / Noise / Smooth Noise / Billiard` の状態更新・評価を実装（全選択可能 18 波形に対応）。
- **`Lfo5Engine.h`**：
  - 旧 7 波形不一致＋波形 `7..18` の `0.5f` 固定停止を撤廃し、`LfoEngine::evaluateWaveX()` 共有＋真の `Random 1/2 / Noise / Smooth Noise / Billiard` 実装へ刷新。
  - `Step` モードを選択波形に対する **4 段階量子化**（`round(x * 4) * 0.25`）へ修正。
  - `computeSyncRate()` に `bpm` 安全ガードを追加、`prepare()` で全内部状態を初期化。
- **`ModPanel.{h,cpp}`**：
  - `ENV FOLLOW` 行に **`Attack`（`envFollowattack`）/ `Release`（`envFollowrelease`）** スライダーを追加（`Depth / Attack / Release` を `slot[0..2]` に整列、注釈を `slot[3]` 以降へ移動し重複解消）。
  - `envFollowdepth` のツールチップ誤表記（LFO4 用オクターブ説明）を修正し、`Attack / Release` ツールチップを追加、`refreshTheme()` に反映。
  - `timerCallback()` の `Sync` 変化時早期 `return;` を `break;` に変更し、同ティックで変調表示を更新。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.6.3 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**
- **プロジェクト内 `/W4` 警告：0 件**（MSVC STL 内部 `xutility(5604,5547)` 2 種のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,894,016 B` / `FileVersion=1.6.3`
- `dist\latest\Quad-Morph Filter.vst3`：`7,444,992 B` / `FileVersion=1.6.3`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,444,992 B` / `FileVersion=1.6.3`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `MOD_LFO4_LFO5_V2` を追加しリンク完了（`7,424,000 B`、全 43 テスト）。
- V1.5.3〜V1.6.2 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.6.2（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **全 DSP 死にコード削除（A/B/C）＋プロジェクト `/W4` 警告ゼロ化（音・挙動不変）**:
  - `TptFilterState.h` / `TptFilter.cpp` / `TptFilter_Spectral.cpp`：`comb_ap_state` / `ap_out_prev` / `kilo_h` / `pa_out_prev` / 未使用 `zplaneCoeffs[].h` 代入を削除。
  - `TptFilter.cpp`：到達不能な `m == 21` および冗長な `m != 14 && m != 21` を削除、`sampleRate` を明示 `float` 化（`C4244` 解消）。
  - `TptFilter_Spectral.cpp`：Model 24 の到達不能な `st.filterType == 2` を削除。
  - `TptFilter_Ladder.cpp`：`t0..t3` を NR ループ内スコープへ移動。
  - `Source/DSP/FilterA_SVF_SIMD.{h,cpp}`：未参照レガシーファイル削除。
  - `Lfo5Engine.h`：未使用 `prevPhase` 削除（`C4189` 解消）。
  - `PluginProcessor.cpp`：`procTptIfNeeded` の未使用引数 `model` 削除（`C4100` 解消）、`attackCoeff`/`releaseCoeff` を明示 `float` 化（`C4244` 解消）。
- **Ableton Light テーマ追加（`idx == 10`、`D:\VST_Project\Wavetable` 準拠・WCAG 監査済み）**:
  - `ColorPalette.h`：`kNumThemes = 11`、`isLight` フラグ、ライトグレー配色（`bg=0xffd0d1d4`, `panel=0xffe0e1e4`, `well=0xffe9eaed`, `track=0xffb4b6bc`, `text=0xff141518`, `textDim=0xff393c43`）および `panelLine`/`grid` コントラスト強化。
  - `PresetBrowser.h`：`refreshTheme()` 新設、3 カラム背景色・選択バー・`TextEditor`・ボタン色・枠線のライトテーマ対応。
  - `QuadMorphLookAndFeel.cpp`：`PopupMenu` ハイライト、`ToggleButton` / `TextEditor` デフォルト色、バー型スライダーの塗り輝度適応テキスト色、ノブ／ボタン／ライブ変調ラインのライトテーマ視認性対応。
  - `PluginProcessor.cpp` / `PluginEditor.cpp` / `ConfigPanel.cpp` / `FilterVisualizer.cpp` / `XYPadComponent.cpp`：`"Ableton Light"` 選択肢追加（既定 `Neon` 維持）、ヘッダーボタン・`PresetBrowser`・`ToggleButton` のテーマ再適用、グラフ塗り／Solo 主線・ドラッグドットのコントラスト最適化。
- **MOD タブ検証（読み取り専用・修正案待ち）**: `Lfo5Engine.h` 波形不一致＆7〜18 固定値停止、`LfoEngine.cpp` `k < 21` off-by-one・LFO4 波形フォールバック、`ModPanel.cpp` `envFollowAttack/Release` 未配置・`envFollowDepth` 誤説明などを検出。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.6.2 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**
- **プロジェクト内 `/W4` 警告：0 件**（MSVC STL 内部 `xutility(5604,5547)` 2 種のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,892,480 B` / `FileVersion=1.6.2`
- `dist\latest\Quad-Morph Filter.vst3`：`7,442,944 B` / `FileVersion=1.6.2`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,442,944 B` / `FileVersion=1.6.2`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- リンク完了（`7,420,928 B`、全 42 テスト）。V1.5.3〜V1.6.1 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.6.1（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 27（Nyquist Anti-alias・案 27-C）**:
  - 旧同一 Q カスケード（`Res=10, 8段` で +76.3 dB 暴走・`Q=0.707` でカットオフ点 -24.1 dB 肩下がり）および毎サンプル係数再計算を撤廃。
  - `TptFilterState.h` に `aa_g / aa_R[8] / aa_h[8]` を追加し、`TptFilter_AnalogEmulation::updateCoeffs()`（`TptFilter.cpp` の `setType()` / `updateCoefficients()` ディスパッチへ追加）で昇順 Q の **厳密 Butterworth 極配置（4/8/12/16 次 = 24/48/72/96 dB/oct）** を事前計算。
  - 純 TPT-BLT 構成により高カットオフでも通過域が完全にフラット（Python 検証 `fc=16kHz, 8段`: `12kHz: 0.00 dB`, `16kHz: -3.01 dB`, `20kHz: -106.68 dB`, `23kHz: -180.00 dB`）。
  - `Type 0..2` を **`Clean / Warm / Bright`** として解放（`type=0=Clean` で後方互換、`Warm`: 前後段 `tanh(1.25x)/1.25` ソフトニー丸め＋最大 `+7.36 dB`、`Clean`: 最大 `+9.61 dB`、`Bright`: 最終 2 段の角強調＋最大 `+17.40 dB`）。
- **UI / Visualizer 同期**: `ModelCapabilities.h`（Model 27 `Clean/Warm/Bright` 解放）、`FilterPanel.cpp`（Type 名・説明文更新）、`FilterVisualizer.cpp`（双一次ワーピング Butterworth 曲線同期）。
- **全 28 モデル死にコード検証（読み取り専用・削除は承認待ち）**: `comb_ap_state` / `ap_out_prev` / `kilo_h` / `pa_out_prev` / `zplaneCoeffs[].h`、`TptFilter.cpp` の到達不能 `m == 21` / `m != 14 && m != 21`、`TptFilter_Spectral.cpp` の到達不能 `filterType == 2`（Model 24）、`FilterA_SVF_SIMD.{h,cpp}`、`Lfo5Engine.h(77)` `prevPhase`、`PluginProcessor.cpp(726)` 未使用引数 `model` を特定。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.6.1 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,891,456 B` / `FileVersion=1.6.1`
- `dist\latest\Quad-Morph Filter.vst3`：`7,440,896 B` / `FileVersion=1.6.1`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,440,896 B` / `FileVersion=1.6.1`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M27_NYQUIST_AA_V2` を追加しリンク完了（`7,419,904 B`、全 42 テスト）。
- V1.5.3〜V1.6.0 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ（数式は Python で確認済み）。

---

## V1.6.0（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 24（Bode Frequency Shifter・案 24-A）**: `bodeShiftHz` / `bodePhaseInc` を `updateCoeffs()` へ移動して毎サンプル `log10()` × 3 を排除（`TptFilter::updateCoefficients()` ディスパッチに `m == 24` を追加）。中央付近の `0 Hz` デッドゾーンスナップ（`|normalized| < 0.005f`）と、フィードバック経路の 3.5 Hz DC ブロッカー（`ms20DcAlpha` 排他共用、`bodeDcX1/Y1`）を追加。Python 検証で Niemitalo 2 次オールパス対の直交位相誤差最大 **`0.66 deg`**（50 Hz〜18 kHz）を確認。
- **Model 25（Z-Plane 2D Morph・案 25-C）**: `TptFilterState::ZPlaneMaps` へ 4 種類の 2D マップ（`Slope 0: Vocal` [後方互換], `1: Brass`, `2: Glass`, `3: Sub-Air`）を共有配置。対数領域バイリニア補間（`exp(lerp(log(f/q)))`）、サンプル単位の `g` スムージング（`zp_target_g` + `kiloSmoothCoef` 排他共用、`zpHasPrevG` 管理）、unity-peak BP（`2*cur_R*bp`）を実装。
- **Model 26（Phased Array・案 26-C）**: 閉形式 1 段 ZDF + 1D 瞬時 NR（`|c*fb| < 0.55 -> F' > 0.45`）へ刷新し、タップ重み和の厳密正規化（`2 / (stages * (stages + 1))`、2/4/8/16 段すべてで合計 `1.000000000000` を Python 検証済み）を適用。`Type 0..3` を **`Blend / Wide / Wet / WideWet`** として全解放（`type=0=Blend` / `type=2=Wet` で既存プリセット完全互換、`Wide` 系は R ch 帰還極性反転によるコーラスレス・ステレオ化）。
- **UI / Visualizer 同期**: `ModelCapabilities.h`（Model 25/26 全 Type・Slope 解放）、`FilterPanel.cpp`（Model 25 Slope マップ名、Model 26 Type 名、Model 24/25/26 説明更新）、`FilterVisualizer.cpp`（Model 24 ガウス山型＋デッドゾーン、Model 25 `ZPlaneMaps` 共有＋対数補間＋`slopeIdx` 反映、Model 26 `isWet = (t == 2 || t == 3)`）。
- **テスト補正**: `V1_VISUALIZER_28_MODELS_AUDIT` 内の Model 24 期待周波数（`logCenter = 2.80103` に対する `fc=5000 Hz` シフト後位置）を `1466 / 534 Hz` から正確な `1598.6 / 401.4 Hz` へ修正。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.6.0 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,888,896 B` / `FileVersion=1.6.0`
- `dist\latest\Quad-Morph Filter.vst3`：`7,438,848 B` / `FileVersion=1.6.0`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,438,848 B` / `FileVersion=1.6.0`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M24_BODE_V2`、`M25_ZPLANE_4MAPS_V2`、`M26_PHASED_ARRAY_ZDF_V2` を追加しリンク完了（`7,414,784 B`、全 41 テスト）。
- V1.5.3〜V1.5.9 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ（数式は Python で確認済み）。

---

## V1.5.9（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 21（Vactrol LPG Buchla 292・案 21-C）**: `attackCoef` / `releaseCoef` / `tailReleaseCoef`（3.2× ロングテール）を `updateCoeffs()` へ移動して毎サンプル `exp()` × 2 を排除。状態依存の 2 段階 CdS 光減衰＋開口度連動 Q（`0.55..0.95`）＋マイルド飽和、`lpgEnv` `[0,1]` クランプ、**`Both / LP / VCA` の 3 モード**（既存互換で `type=0` が `Both`）を実装。
- **Model 22（Modal Resonator・案 22-B）**: `0.38..0.45 * sr` のナイキストフェードアウト（`modal_gain`）で高次モード団子化を解消、全バンド **unity-peak BP (`2R*bp`)**、モノラル互換な奇数/偶数ステレオパン分布（`±0.35`）、仮ラベル `"Type0..3"` を **`"Wet / Add / Sub / Sat"`** へ刷新。
- **Model 23（Waveguide Mesh・案 23-B）**: ステートレス **3 次 Lagrange FIR 補間**＋ `4 ms` サンプル単位遅延スムージング（`combDelaySmoothed` 排他共用、`setModel(23)` スナップ）＋多段微小デチューン（`±1.4%`）＋励振前 14 kHz 高域吸収（`0.82*scat + 0.18*damp`）。
- **UI / Visualizer 同期**: `ModelCapabilities.h`（Model 21 `Both/LP/VCA` 解放）、`FilterPanel.cpp`（Model 21/22 Type 名・Model 21/22/23 説明更新）、`FilterVisualizer.cpp`（Model 21 VCA フラット & Q 連動、Model 22 unity BP & ナイキストフェード）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.9 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,888,384 B` / `FileVersion=1.5.9`
- `dist\latest\Quad-Morph Filter.vst3`：`7,438,848 B` / `FileVersion=1.5.9`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,438,848 B` / `FileVersion=1.5.9`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M21_LPG_292_V2`、`M22_MODAL_V2`、`M23_WAVEGUIDE_V2` を追加しリンク完了（`7,410,176 B`、全 38 テスト）。
- V1.5.3〜V1.5.8 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.5.8（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 18（Chebyshev Type I・案 18-B）**: 昇順 Q 配置（`pIdx = (stages - 1) - k` で中間段ピーク低減）、安全な `Q <= 18` 上限、`Type 1 (BP)` の各段 unity-peak 正規化（`2R*bp`）。
- **Model 19（Bessel-Thomson・案 19-B）**: 旧 Butterworth 近似を撤廃し、Python 逆ベッセル多項式根（Durand-Kerner 法）で算出した **厳密な `-3 dB` 正規化 Bessel-Thomson 極テーブル（2/4/8/16 次、昇順 Q）** を `TptFilterState::BesselTable` に共有配置。`Phase (Res)` で真の Bessel ↔ Butterworth へ滑らかにモーフ、`Type 1 (BP)` unity-peak 正規化。
- **Model 20（Elliptic / Cauer・案 20-B）**: 旧単一零点 `fz` 重複を撤廃し、**セクションごとの分散阻止域零点**（`LP: fc / (xi*cos(th))`, `HP: fc * xi * cos(th)` 鏡像、`a = gp/gz` [LP] / `gz/gp` [HP]、`setType()` 再計算トリガ追加）で最近接零点と最高 Q 極をペアリング＆昇順 Q 配置。`Q <= 18` 上限、`Type 1 (BP)` unity-peak 正規化。
- **UI / Visualizer 同期**: `FilterPanel.cpp`（Model 18/19/20 説明更新）、`FilterVisualizer.cpp`（`BesselTable` 共有・分散 Elliptic LP/HP 零点・全モデル unity BP）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.8 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,886,336 B` / `FileVersion=1.5.8`
- `dist\latest\Quad-Morph Filter.vst3`：`7,436,288 B` / `FileVersion=1.5.8`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,436,288 B` / `FileVersion=1.5.8`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M18_CHEBYSHEV_V2`、`M19_BESSEL_EXACT_V2`、`M20_ELLIPTIC_MULTIZERO_V2` を追加しリンク完了（`7,404,032 B`、全 35 テスト）。
- V1.5.3〜V1.5.7 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.5.7（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 15（Roland Jupiter IR3109・案 15-B）**: 既存の `processOtaLadderStage` を `driveScale` 対応へ拡張し、広いヘッドルーム（`driveScale = 0.80`）＋極微量の偶数次バイアス `{+0.008, -0.006, +0.007, -0.005}`＋厚めの `bassComp = 0.55` の 4 段 ZDF-NR へ刷新。DC オフセット `1e-6` と `comp` ブーストを撤廃。
- **Model 16（EDP Wasp CMOS・案 16-B）**: 旧状態更新外側クリップを撤廃し、C¹ 連続単調増加な非対称 CMOS 飽和（正側 `v/(1+2.2v)` / 負側 `v/(1-1.1v)`）を BP 帰還の瞬時 ZDF-NR（`f' >= 1.0`）へ統合。各段出力に 3.5 Hz DC ブロッカー（`ms20DcAlpha` 排他共用）を追加して直流オフセットを除去。
- **Model 17（Butterworth・案 17-B）**: `BiquadCoeffs::nyqMatch` を追加し、`Type 0 (LP)` への Vicanek-TPT マッチド LP 補正（`setType()` での係数再計算トリガ追加）、`Type 1 (BP)` の各段 unity-peak 正規化（`2R*bp`）、高次でも暴れない穏やかな `qBoost`（`1.0..2.2`, `Q <= 12`）を適用。
- **UI / Visualizer 同期**: `FilterPanel.cpp`（Model 15/16/17 説明更新）、`FilterVisualizer.cpp`（Model 15 `bassComp=0.55` 合流、Model 17 `qBoost=1.0..2.2` / `Q <= 12` / unity BP 同期）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.7 -SkipCopy -BuildTests`：初回のみ `processMoogStage` 側へ誤混入した `invDrive` 1 箇所で自動ロールバック → 修正後 **`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,885,312 B` / `FileVersion=1.5.7`
- `dist\latest\Quad-Morph Filter.vst3`：`7,435,264 B` / `FileVersion=1.5.7`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,435,264 B` / `FileVersion=1.5.7`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M15_JUPITER_IR3109_V2`、`M16_WASP_CMOS_V2`、`M17_BUTTERWORTH_V2` を追加しリンク完了（`7,399,424 B`、全 32 テスト）。
- V1.5.3〜V1.5.6 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.5.6（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 12（CEM3320・案 12-B）**: ゼロバイアス対称 `tanh` の 4 段 OTA ZDF-NR（`processOtaLadderStage`）、控えめな `bassComp = 0.20`（タイトな OB-Xa / Prophet-5 Rev 3 キャラ）、専用 2 極（`0.45*k`）、飽和後 `uSat` 基準の `HP`/`Notch`、決定論的熱雑音シード（DC オフセット `1e-6` 撤廃）、`comp` ブースト撤廃。
- **Model 13（SSM2040・案 13-B）**: 死にコード `ssm2040Sat`（状態変数と非線形出力が乖離していた旧明示実装）を撤廃し、**交互反転バイアス `{+0.055, -0.055, +0.055, -0.055}` の 4 段非対称 ZDF-NR**、`bassComp = 0.30`、`r_scale = 4.8`（Prophet-5 Rev 1/2 の太くグリージーな発振）、決定論的熱雑音シード、`comp` ブースト撤廃。
- **Model 14（CS-80 IG00156・案 14-B）**: 旧入力ファズ化（`1 + res*0.2`）を撤廃し、マイルドな入力飽和（`1.15x`）＋ **内部 BP レール風非対称ソフト飽和の瞬時 ZDF-NR**＋ `Q: 0.5..8.5` のダンピング制御（暴走せず太く吠える）＋ Type 0 (LP) の Vicanek-TPT マッチド LP 補正へ刷新。
- **UI / Visualizer 同期**: `FilterPanel.cpp`（Model 12/13/14 説明更新）、`FilterVisualizer.cpp`（Model 12/13 の 2 極/4 極 `bassComp`・`r_scale`、Model 14 の最大 Q `8.5` 同期）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.6 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,885,824 B` / `FileVersion=1.5.6`
- `dist\latest\Quad-Morph Filter.vst3`：`7,435,776 B` / `FileVersion=1.5.6`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,435,776 B` / `FileVersion=1.5.6`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M12_CEM3320_V2`、`M13_SSM2040_V2`、`M14_CS80_IG00156_V2` を追加しリンク完了（`7,397,376 B`、全 29 テスト）。
- V1.5.3〜V1.5.5 と同様に Windows 側で `Access is denied` となるため自動実行はスキップ。

---

## V1.5.5（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 9（Wavefolder・案 9-B + `HVSE` ADAA 知見）**:
  - `double` 精度の **2 次 ADAA `sin(x + b) - sin(b)`**（`F1 = -cos(x+b)-sin(b)x`, `F2 = -sin(x+b)-0.5*sin(b)x^2`）へ刷新。`HVSE` 式の 2 階微分テイラーフォールバック（`dx^2/24 * cos`）＋ Parker の三角折り返し極限（`x0 ~ x2`）で特異点と情報落ちを防止。
  - 多段折り返しゲインを根本修正（旧 `fold_gain^(1/N)` は `8x` で `1.334 < pi/2` となり折り返さなかった）→ 段 0 は `1.0..7.5`、段 1+ は `1.0..2.35`（`> pi/2`）に設定し、`Type` 別バイアス `{0.06, 0.00, 0.12, 0.04}` で West Coast 風の倍音バリエーションを付与。余分な `comp` を除去。
- **Model 10（FDN Reverb・案 10-C + `Ambience` FDN 知見）**:
  - **8 遅延ライン**（先頭 4 本の遅延比 `{1.0, 1.313, 1.637, 1.911}` を維持し Issue #4/#6 テスト互換を確保、追加 4 本 `{1.073, 1.229, 1.471, 1.777}`）＋ **正規化 8×8 FWHT** ＋ **`Ambience` 由来の 3 段 Givens 時間変動ユニタリ回転（制御レート 16 smp、決定論的平滑ランダム源 `±0.10 rad`）** へ全面拡張。
  - **ステートレス 3 次 Lagrange 補間**＋ 非同期サイン遅延モジュレーション（`fb` 連動）、**SR 非依存ダンピング LP**（Room `6.5 kHz` / Hall `3.8 kHz` / Cave `1.8 kHz` / Plate `11 kHz`）、R チャンネル遅延デコリレーション＋左右直交 Hadamard 出力タップ、**エネルギー正規化入力 `sqrt(1 - fb^2)`**（`fb=0.98` で従来比 `+20 dB`）＋安全ソフトリミッター `2*tanh(0.5*x)`。
- **Model 11（Phase Shift / Disperser・案 11-B）**:
  - `Spread = 0` 付近で全段を `fc` に集中・高 Q 化（`Q: 3.2 -> 0.95`）し、`Spread` 上昇で `±1.6 oct` へ拡散する直感的 Disperser チューニングへ刷新。`kiloSmoothCoef`（`τ = 3 ms`）によるサンプル単位 `g` スムージングを追加、`comp` を除去。
- **UI / Visualizer 同期**: `FilterPanel.cpp`（Model 9/10/11 説明更新）、`FilterVisualizer.cpp`（Model 9 余分ブースト除去、Model 10 全 8 ライン＋SR 非依存ダンピング LP 応答、Model 11 実音通りの **`0 dB` フラット描画＋分散位置ガイドティック**）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.5 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,883,776 B` / `FileVersion=1.5.5`
- `dist\latest\Quad-Morph Filter.vst3`：`7,434,240 B` / `FileVersion=1.5.5`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,434,240 B` / `FileVersion=1.5.5`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M9_WAVEFOLDER_ADAA2_V2`、`M10_FDN_8LINE_GIVENS_V2`、`M11_DISPERSER_V2` を追加しリンク完了（`7,392,768 B`、全 26 テスト）。
- V1.5.3 / V1.5.4 同様に Windows 側で `Access is denied` となるため自動実行はスキップ（回避行為なし）。ユーザー側での手動実行後に生数値を追記する。

---

## V1.5.4（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 6（Comb Filter・案 6-B）**: ステートレス 3 次 Lagrange (cubic) FIR 補間へ刷新（LFO / Cutoff 掃引時の IIR 再帰クリックを解消＋群遅延誤差ゼロ）、`dInt ∈ [2, kCombBufMask-3]` 下限保護、SR 非依存 `4 ms` サンプル単位遅延スムージング、`Type` 別キャラクター明確化（`Warm`: 4.5 kHz 1 極 LP ダンピング + `tanh`、`Metal`: 浅い 14 kHz ダンピング + 非対称 `tanh`、`Comb`: クリーン FF `+fb`、`Phase`: クリーン FF `-fb`）。
- **Model 7（MS-20 Korg35 Sallen-Key・案 7-B）**: 旧 1 サンプル遅延 2 段 LP 構造を廃止し、Zavalishin / Pirkle AN-5 準拠の真の ZDF-TPT Korg35 Sallen-Key（2 極 LP / BP / 2 極 HP / Notch）へ刷新。正帰還 BP 経路にゼロ中心非対称シリコンダイオード飽和＋1 次元 NR（最大 6 回、`kMax = 2.85` [単段] / `2.40` [多段]、最悪 `F' >= 0.2875`）、決定論的熱雑音シード、出力 3.5 Hz DC ブロッカーを統合。
- **Model 8（All-Pass Phaser・案 8-B）**: 1 サンプル遅延 `ap_out_prev` を廃止し、`N` 段 1 次 TPT APF チェーンの閉形式 ZDF（`y_N = α*u + β`、`|\alpha| < 1`）＋ フィードバック飽和 1 次元瞬時 NR（大域収束 `F' > 0.05`）へ刷新。`Type 2 (Warm)`（段分散 + 非対称 OTA 飽和）と `Type 3 (Wide)`（`-FB` + 段分散 + L/R `±0.14 oct` ステレオオフセット）を解放し、`Auto OS` を `2×`（factor 1）へ引き上げ。
- **UI / Visualizer 同期**: `ModelCapabilities.h`（Model 8 全 4 Type 有効）、`FilterPanel.cpp`（Model 8 `+FB / -FB / Warm / Wide` + 説明更新）、`FilterVisualizer.cpp`（Model 6 `Warm/Metal` ダンピング LP 複素応答、Model 7 真の Sallen-Key 伝達関数、Model 8 `Warm/Wide` 段分散位相和）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.4 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,875,584 B` / `FileVersion=1.5.4`
- `dist\latest\Quad-Morph Filter.vst3`：`7,425,536 B` / `FileVersion=1.5.4`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,425,536 B` / `FileVersion=1.5.4` / `ProductVersion=1.5.4`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（OS 側ブロック）
- `M6_COMB_V2`、`M7_MS20_KORG35_V2`、`M8_PHASER_ZDF_V2` を追加しリンク完了（全 23 テスト）。
- 起動時に V1.5.3 と同様に Windows 側で **`Access is denied`** が返り未実行。ユーザー側での実行確認後に生数値を追記する。

---

## V1.5.3（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **Model 3（SEM Oberheim・案 3-B）**: 軽い入力 OTA 飽和（`tanh(out * 1.1) / 1.1`）、`bp + A*tanh(bp) = B` に対する瞬時 ZDF-NR（最大 6 回、`f'(bp) >= 1`）、多段 `floorQ`、Type 0 (LP) への Vicanek-TPT マッチド LP 補正を適用。
- **Model 4（Bitcrush / SRR・案 4-B）**: 最小ビット深度 `2 -> 3` bit 引き上げ、決定論的 TPDF ディザ（`noiseRng[ch]`、`[-1, +1]` LSB）、ラップ時クロックエッジ線形補間（`srrPrevHeld[2]`）、Type 連動再構成フィルター（`Warm` LP+tanh / `Focus` unity-peak BP / `Bright` HP+tanh / `Hollow` Notch）。
- **Model 5（Formant / Vowel・案 5-B）**: `TptFilterState::FormantTable` を共有定数として 4 バンド（`F1..F4`、Peterson & Barney / Klatt 準拠）へ拡張。独立バンド幅 `BW` スケーリング、unity-peak BP（`2R*bp`）、位相同期交互ゲイン `{+1.0, -0.55, +0.25, -0.15}`、軽い声道 `tanh` 飽和、`Type` を VTL（`Female 1.18 / Male 1.00 / Child 1.38 / Monster 0.72`）に割当（`type=1` が既存互換標準）。
- **UI 修正 1（ConfigPanel）**: 左カラム縦余白超過を修正し（`infoArea: 48->40`, 下余白 `8->4`, 行間 `8->5`, セクション間 `14->8`）、`OVERSAMPLING` ComboBox に所定の `22 px` 高さを確保。
- **UI 修正 2 + 全 28 モデル描画監査（FilterVisualizer）**:
  - `dbToNormalizedY()` を `0 dB` 以上 `sqrt` から C¹ 連続 `log1p`（`kLogC = 0.02506783f`）へ置換し、`0 dB` の折れ曲がりを解消。
  - `kSmoothR` を `6 -> 1` に縮小（ピーク・ノッチの潰れ防止）。
  - `readSnapshots()` に `xyDepth` / `cutoffAlgo` / `isLfoSpreadActive(1/2)` / 実 `sampleRate` を同期。
  - `magnitudeFor()` の全 28 モデル監査差分を反映: Model 0（`comp` 除去、`floorQ`、unity-peak BP）、Model 1（2 極 `0.45*k` と `bassComp = 0.45`、4 極 BP/Notch）、Model 2（18nF/33nF 結合 + 160 Hz FB HPF 複素伝達関数）、Model 3（`comp` 除去、`floorQ`）、Model 4（unity-peak BP）、Model 5（4 バンド複素合成 + VTL）、Model 6 / 23（実 `sampleRate` 使用）、Model 10（全 4 遅延比平均）、Model 24（`Up`/`Down` 符号反映）、Model 26（`depth` 上限 `0.55`）。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### ビルド・スモーク検証・デプロイ結果
- `build.ps1 -SetVersion 1.5.3 -SkipCopy -BuildTests`：**`BUILD_EXIT=0`**（新規 `/W4` 警告 **0**。既存警告のみ）。
- Standalone 4 秒スモーク起動：**`SMOKE_EXITED_EARLY=False RESPONDING=True`**
- `dist\latest\Quad-Morph Filter.exe`：`7,872,000 B` / `FileVersion=1.5.3` / `ProductVersion=1.5.3`
- `dist\latest\Quad-Morph Filter.vst3`：`7,422,464 B` / `FileVersion=1.5.3` / `ProductVersion=1.5.3`
- `C:\Program Files\Common Files\VST3\Quad-Morph Filter.vst3`：`7,422,464 B` / `FileVersion=1.5.3` / `ProductVersion=1.5.3`（`ROBOCOPY_EXIT=1`）

### 単体テスト（`QuadMorphFilterTests.exe`）— 保留（環境ブロック）
- `V1_VISUALIZER_28_MODELS_AUDIT`、`M3_SEM_V2`、`M4_BITCRUSH_V2`、`M5_FORMANT_V2` を含む全 20 項目のテストを追加しリンク完了（`7,357,440 B`）。
- ただし `QuadMorphFilterTests.exe` 起動時に Windows 側で **`Access is denied`** が返り（サンドボックス内・外・`Start-Process` いずれも同様、`OPENREAD=OK`、ACL は `RX` あり）、未実行。ユーザー側でのセキュリティ通知確認・手動実行後に生ログを追記する。

---

## V1.5.2（2026-12-26、Windows x64 / MSVC 19.51 / Ninja / JUCE 9.0.4）

### 変更対象
- **案 L-B（`Source/DSP/MasterLimiter.h` 新設 + Config タブ 2 カラム化）**:
  - `SYNTH` の ADAA1 クリッパー（閉形式 C¹ 2 次ソフトニー拡張）＋ `Wavetable` の `NaN/Inf` 防御・ステレオリンク ＋ `MITOSIS` の 2 ms ルックアヘッド（O(1) 単調循環 deque＋移動平均アタック）＋ 4× True-Peak（2 ms: 16 タップ窓付き sinc、0 ms: 4 点 Catmull-Rom）＋ デュアルステージ Auto Release を統合。
  - 既存 `limiterCeiling` ID は完全互換維持。`limiterEnabled` / `limiterMode` / `limiterLookahead` / `limiterTruePeak` / `limiterLink` / `limiterRelease` / `limiterAutoRel` / `limiterDrive` / `limiterKnee` の 9 パラメーターと Config タブ内 GR メーター・実レイテンシ表示を追加。
- **Model 0（Clean SVF・案 0-B）**: `comp` 除外（ユニティ通過域）、低 Res 過減衰フロア、Vicanek-TPT マッチド LP（`lp - A_nyq * hp`、`R = (1 + A_nyq)/(2Q)`）、ユニティピーク BP（`2R·bp`）、16 サンプルサブブロック内 `g` 線形補間。
- **Model 1（Moog Ladder・案 1-C）**: 4 段フル `tanh` 非線形 ZDF ラダー（ループ内ナイーブ ADAA1 廃止＋`moogAdaaPrevInput` 削除）、個体差ミスマッチ `{0.994, 1.005, 0.997, 1.003}`＋ゼロ中心微小バイアス（偶数次倍音）、`bassComp = 0.45`、連続 NR（`k = 4.0` 段差解消）、決定論的 xorshift32 熱雑音シード、2 極（12 dB）専用フィードバック。
- **Model 2（TB-303 Diode Ladder・案 2-B）**: Stinchcombe / Open303 準拠の双方向結合 ZDF ダイオードラダー（`C1 = 18 nF / C2-4 = 33 nF`, `k_osc ≈ 21.56`）、事前計算 Thomas 分解、**帰還経路専用 160 Hz HPF**（出力は 8 Hz DC ブロッカーのみで低域維持）、Accent 連動ドライブ＋ゼロ中心非対称ダイオード飽和、大域収束 NR（`f'(v) >= 1`）、決定論的热雑音シード、未使用 `diodePrevY4` 削除。

### 静的スキャン（`Tools/static_scan.py`）
- `String::formatted.*%s` : **0**
- `UI non-ASCII literals` : **0**

### 検証結果（`QuadMorphFilterTests`、`EXIT=0`, `failures=0`）
生ログ: `verification/v152_tests.txt`（全 16 項目 PASS）。

| テスト項目 | 基準 | V1.5.2 実測値 | 合否 |
|---|---|---|---|
| `sizeof(TptFilterState)` | — | `1,052,104 B (1.003365 MiB)` | OK |
| `G1_SNAPSHOT_28_MODELS` | 全 28 有限 | all 28 finite (`changed_vs_base=27`) | **PASS** |
| `G2_MULTISR_28X4` | 0/112 bad | `bad=0/112` | **PASS** |
| `T1`–`T7` / `P1` | 全回帰維持 | 全項目 PASS（`allocs=0`, `4/4 SR ok`） | **PASS** |
| `T8_ISSUE8_OS_LATENCY_ALIGN` | `exactInt=1`, `|A-B|<=2`, `dw50Spikes==1` | `lat=(0/4/6) exactInt=1 peakA=17 peakB=17 peakDW50=17 dw50Spikes=1 procLat=102` | **PASS** |
| `L1_MASTER_LIMITER_LA_TP_LINK` | `ISP<=+0.15dB`, `|LR|<=0.05dB`, `nanSafe=1`, `allocs=0` | `lat=102 ISP=-0.073dB LRbalErr=0.000dB nanSafe=1 allocs=0` | **PASS** |
| `L2_MASTER_LIMITER_CLIP_HYBRID` | 全出力 `<= ceil`, `clipLat=0` | `ceil=0.9441 pkHard=0.9441 pkSoft=0.9441 pkHyb=0.9437 clipLat=0/0` | **PASS** |
| `M0_CLEAN_SVF_V2` | `passbandDiff<0.5dB`, `|lp18k-(-7.83)|<1.5dB`, `|bp|<1dB` | `passbandDiff=0.06dB lp18k=-8.51dB bp1k@Q5=-0.02dB` | **PASS** |
| `M1_MOOG_LADDER_V2` | `bassDelta>-6dB`, `detDiff==0`, 有限 | `bassDelta=-1.31dB detDiff=0.00 oscPk=0.12 finite=1` | **PASS** |
| `M2_TB303_COUPLED_V2` | Accent 差 `>0.02`, `bass60>0.05`, 有限 | `accDiff(0,1)=0.028 accDiff(1,2)=0.034 bass60Rms=0.211 finite=1` | **PASS** |

- Standalone 4 秒スモーク起動：`SMOKE_EXITED_EARLY=False RESPONDING=True`
- `dist\latest\Quad-Morph Filter.exe`：`7,867,392 B` / `1.5.2`
- `dist\latest\Quad-Morph Filter.vst3`：`7,417,856 B` / `1.5.2`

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
