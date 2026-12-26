// ==========================================
// UI/ConfigPanel.h   (V1.5.2: 2-column layout with LIMITER / CLIPPER section)
//
// CONFIG tab:
//   LEFT  : MORPH (Blend / Cutoff Algo / XY Depth), DISPLAY (Theme), QUALITY (OS)
//   RIGHT : LIMITER / CLIPPER (On / Mode / Lookahead / True Peak / Auto Rel /
//                              Link / Drive / Clip Knee / Release / Ceiling + GR meter)
//   BOTTOM: Plugin info
// ==========================================
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

#include "ColorPalette.h"
#include "UiCommon.h"

class QuadMorphFilterAudioProcessor;

class ConfigPanel : public juce::Component,
                    private juce::Timer
{
public:
    explicit ConfigPanel(QuadMorphFilterAudioProcessor& p);
    ~ConfigPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void refreshTheme();

    std::function<void(int)> onThemeChanged;

private:
    void timerCallback() override;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    QuadMorphFilterAudioProcessor& processor;

    // ---- LEFT: MORPH ----
    juce::ComboBox morphBlendCombo, cutoffAlgoCombo;
    std::unique_ptr<ComboAtt> morphBlendAtt, cutoffAlgoAtt;
    juce::Slider xyDepthSlider;
    std::unique_ptr<SliderAtt> xyDepthAtt;

    // ---- LEFT: DISPLAY ----
    juce::ComboBox themeCombo;
    std::unique_ptr<ComboAtt> themeAtt;

    // ---- LEFT: QUALITY ----
    juce::ComboBox osModeCombo;
    std::unique_ptr<ComboAtt> osModeAtt;

    // ---- RIGHT: LIMITER / CLIPPER ----
    juce::ToggleButton limEnableBtn   { "ON" };
    juce::ToggleButton limTpBtn       { "TRUE PEAK" };
    juce::ToggleButton limAutoRelBtn  { "AUTO REL" };
    juce::ComboBox     limModeCombo;
    juce::ComboBox     limLookaheadCombo;
    juce::Slider       limLinkSlider;
    juce::Slider       limDriveSlider;
    juce::Slider       limKneeSlider;
    juce::Slider       limReleaseSlider;
    juce::Slider       limCeilingSlider;

    std::unique_ptr<ButtonAtt> limEnableAtt, limTpAtt, limAutoRelAtt;
    std::unique_ptr<ComboAtt>  limModeAtt, limLookaheadAtt;
    std::unique_ptr<SliderAtt> limLinkAtt, limDriveAtt, limKneeAtt, limReleaseAtt, limCeilingAtt;

    float displayedGrDb = 0.0f;

    juce::Rectangle<int> morphHeaderArea, morphRow1, morphRow2, morphRow3;
    juce::Rectangle<int> displayHeaderArea, displayRowArea;
    juce::Rectangle<int> qualityHeaderArea, osRowArea;

    juce::Rectangle<int> limHeaderArea, limMeterArea;
    juce::Rectangle<int> limRow1, limRow2, limRow3, limRow4, limStatusArea;
    juce::Rectangle<int> infoArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ConfigPanel)
};
