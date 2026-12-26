// ==========================================
// UI/ConfigPanel.cpp   (V1.5.3: fix left-column vertical overflow for OS ComboBox)
// ==========================================
#include "ConfigPanel.h"
#include "../PluginProcessor.h"

#ifndef QUADMORPH_VERSION
 #define QUADMORPH_VERSION "2.0.0"
#endif

namespace
{
    constexpr int kLeftLabelW = 92;
    constexpr int kComboW     = 148;
    constexpr int kGapCols    = 32;
}

// ==========================================================================
ConfigPanel::ConfigPanel(QuadMorphFilterAudioProcessor& p)
    : processor(p)
{
    auto setupBarSlider = [this](juce::Slider& s, const char* name, QMUI::Unit unit,
                                 juce::Colour col, const char* info)
    {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setName(name);
        s.getProperties().set("qmUnit", static_cast<int>(unit));
        s.setColour(juce::Slider::thumbColourId, col);
        addAndMakeVisible(s);
        QMUI::setInfo(s, info);
    };

    // ---- LEFT: MORPH ----
    morphBlendCombo.addItemList({ "Equal Power", "Linear", "Smoothstep", "Radial" }, 1);
    addAndMakeVisible(morphBlendCombo);
    morphBlendAtt = std::make_unique<ComboAtt>(processor.apvts, "morphBlend", morphBlendCombo);
    QMUI::setInfo(morphBlendCombo,
        "MORPH BLEND  -  how the four filters are mixed as the XY position moves. "
        "Equal Power keeps the level steady across the pad. Linear is a plain bilinear "
        "crossfade and dips in the middle. Smoothstep pulls towards the corners. "
        "Radial makes the nearest corner dominant for a sharp four-way split.");

    cutoffAlgoCombo.addItemList({ "Absolute", "Relative", "Zone" }, 1);
    addAndMakeVisible(cutoffAlgoCombo);
    cutoffAlgoAtt = std::make_unique<ComboAtt>(processor.apvts, "cutoffAlgo", cutoffAlgoCombo);
    QMUI::setInfo(cutoffAlgoCombo,
        "CUTOFF ALGO  -  how the XY position maps onto cutoff and resonance. "
        "Absolute sweeps the full 20 Hz to 20 kHz range. Relative gives plus or minus "
        "four octaves around 632 Hz. Zone uses asymmetric ranges for the upper and "
        "lower halves. This has no effect until XY DEPTH is raised above zero.");

    setupBarSlider(xyDepthSlider, "XY Depth", QMUI::Unit::Pct, QMColors::accentMorph,
        "XY DEPTH  -  how strongly the Cutoff Algo mapping drives every filter's cutoff "
        "and resonance. At 0% the Cut and Res sliders are used unchanged.");
    xyDepthAtt = std::make_unique<SliderAtt>(processor.apvts, "xyDepth", xyDepthSlider);

    // ---- LEFT: DISPLAY ----
    themeCombo.addItemList(QMColors::getThemeNames(), 1);
    addAndMakeVisible(themeCombo);
    themeAtt = std::make_unique<ComboAtt>(processor.apvts, "colorTheme", themeCombo);
    QMUI::setInfo(themeCombo,
        "COLOR THEME  -  display only, it never touches the audio. The choice is stored "
        "with the plugin state, so a project reopens with the same look.");

    themeCombo.onChange = [this]
    {
        if (onThemeChanged != nullptr)
            onThemeChanged(themeCombo.getSelectedItemIndex());
    };

    // ---- LEFT: QUALITY ----
    osModeCombo.addItemList({ "Off", "Auto", "2x", "4x" }, 1);
    addAndMakeVisible(osModeCombo);
    osModeAtt = std::make_unique<ComboAtt>(processor.apvts, "osMode", osModeCombo);
    QMUI::setInfo(osModeCombo,
        "OVERSAMPLING  -  runs the filters at a higher internal rate to reduce aliasing "
        "from nonlinear models. Auto aligns all active filters to the highest rate needed.");

    // ---- RIGHT: LIMITER / CLIPPER ----
    addAndMakeVisible(limEnableBtn);
    limEnableAtt = std::make_unique<ButtonAtt>(processor.apvts, "limiterEnabled", limEnableBtn);
    QMUI::setInfo(limEnableBtn,
        "LIMITER ENABLE  -  master output protection stage (ADAA1 clipper + true-peak limiter).");

    limModeCombo.addItemList({ "Limit", "Clip", "Hybrid" }, 1);
    addAndMakeVisible(limModeCombo);
    limModeAtt = std::make_unique<ComboAtt>(processor.apvts, "limiterMode", limModeCombo);
    QMUI::setInfo(limModeCombo,
        "LIMITER MODE  -  Limit: transparent gain limiting. Clip: zero-latency ADAA1 soft/hard "
        "clipper. Hybrid: ADAA1 clipper followed by true-peak limiter for clean loudness.");

    limLookaheadCombo.addItemList({ "0 ms", "2 ms" }, 1);
    addAndMakeVisible(limLookaheadCombo);
    limLookaheadAtt = std::make_unique<ComboAtt>(processor.apvts, "limiterLookahead", limLookaheadCombo);
    QMUI::setInfo(limLookaheadCombo,
        "LOOKAHEAD  -  0 ms for live zero-latency monitoring, or 2 ms for ultra-clean "
        "predictive limiting (automatically reported to the host for PDC).");

    addAndMakeVisible(limTpBtn);
    limTpAtt = std::make_unique<ButtonAtt>(processor.apvts, "limiterTruePeak", limTpBtn);
    QMUI::setInfo(limTpBtn,
        "TRUE PEAK (4x ISP)  -  detects inter-sample peaks between samples to prevent D/A clipping.");

    addAndMakeVisible(limAutoRelBtn);
    limAutoRelAtt = std::make_unique<ButtonAtt>(processor.apvts, "limiterAutoRel", limAutoRelBtn);
    QMUI::setInfo(limAutoRelBtn,
        "AUTO RELEASE  -  dual-stage program-dependent release: fast recovery on transients, "
        "slower smooth recovery on sustained limiting.");

    setupBarSlider(limLinkSlider, "Link", QMUI::Unit::Pct, QMColors::accentOut,
        "STEREO LINK  -  100% links L/R gain reduction to lock the stereo image.");
    limLinkAtt = std::make_unique<SliderAtt>(processor.apvts, "limiterLink", limLinkSlider);

    setupBarSlider(limDriveSlider, "Drive", QMUI::Unit::Db, QMColors::accentOut,
        "DRIVE  -  pre-limiter/clipper input gain (-12 to +24 dB).");
    limDriveAtt = std::make_unique<SliderAtt>(processor.apvts, "limiterDrive", limDriveSlider);

    setupBarSlider(limKneeSlider, "Clip Knee", QMUI::Unit::Pct, QMColors::accentOut,
        "CLIP KNEE  -  0% is hard ADAA1 clipping, 100% is smooth quadratic soft clipping.");
    limKneeAtt = std::make_unique<SliderAtt>(processor.apvts, "limiterKnee", limKneeSlider);

    setupBarSlider(limReleaseSlider, "Release", QMUI::Unit::Ms, QMColors::accentOut,
        "RELEASE  -  manual release time when AUTO REL is off (5 to 500 ms).");
    limReleaseAtt = std::make_unique<SliderAtt>(processor.apvts, "limiterRelease", limReleaseSlider);

    setupBarSlider(limCeilingSlider, "Ceiling", QMUI::Unit::Db, QMColors::accentOut,
        "CEILING  -  maximum output peak / true-peak ceiling (-36 to 0 dBFS).");
    limCeilingAtt = std::make_unique<SliderAtt>(processor.apvts, "limiterCeiling", limCeilingSlider);

    startTimerHz(30);
}

// ==========================================================================
ConfigPanel::~ConfigPanel()
{
    stopTimer();
}

// ==========================================================================
void ConfigPanel::timerCallback()
{
    if (!isVisible())
        return;

    const float targetGr = processor.getLimiterGrDb();
    if (targetGr < displayedGrDb)
        displayedGrDb = targetGr;
    else
        displayedGrDb = displayedGrDb * 0.85f + targetGr * 0.15f;

    if (std::abs(displayedGrDb) < 0.05f)
        displayedGrDb = 0.0f;

    repaint(limMeterArea.expanded(2));
    repaint(limStatusArea.expanded(2));
}

// ==========================================================================
void ConfigPanel::refreshTheme()
{
    for (auto* b : { &limEnableBtn, &limTpBtn, &limAutoRelBtn })
    {
        b->setColour(juce::ToggleButton::textColourId, QMColors::text);
        b->setColour(juce::ToggleButton::tickColourId, QMColors::accentOut);
        b->setColour(juce::ToggleButton::tickDisabledColourId, QMColors::textDim);
        b->repaint();
    }
    xyDepthSlider.setColour(juce::Slider::thumbColourId, QMColors::accentMorph);
    limLinkSlider.setColour(juce::Slider::thumbColourId, QMColors::accentOut);
    limDriveSlider.setColour(juce::Slider::thumbColourId, QMColors::accentOut);
    limKneeSlider.setColour(juce::Slider::thumbColourId, QMColors::accentOut);
    limReleaseSlider.setColour(juce::Slider::thumbColourId, QMColors::accentOut);
    limCeilingSlider.setColour(juce::Slider::thumbColourId, QMColors::accentOut);
    repaint();
}

// ==========================================================================
void ConfigPanel::resized()
{
    auto full = getLocalBounds().reduced(QMUI::kMargin, 0);
    infoArea = full.removeFromBottom(40);
    full.removeFromBottom(4);

    const int colW = (full.getWidth() - kGapCols) / 2;
    auto left  = full.removeFromLeft(colW);
    full.removeFromLeft(kGapCols);
    auto right = full;

    // ---- LEFT COLUMN ----
    morphHeaderArea = left.removeFromTop(QMUI::kHeadH);
    left.removeFromTop(5);

    morphRow1 = left.removeFromTop(QMUI::kCtrlH);
    {
        auto r = morphRow1;
        r.removeFromLeft(kLeftLabelW);
        morphBlendCombo.setBounds(r.removeFromLeft(kComboW));
    }
    left.removeFromTop(5);

    morphRow2 = left.removeFromTop(QMUI::kCtrlH);
    {
        auto r = morphRow2;
        r.removeFromLeft(kLeftLabelW);
        cutoffAlgoCombo.setBounds(r.removeFromLeft(kComboW));
    }
    left.removeFromTop(5);

    morphRow3 = left.removeFromTop(QMUI::kCtrlH);
    {
        auto r = morphRow3;
        r.removeFromLeft(kLeftLabelW);
        xyDepthSlider.setBounds(r.removeFromLeft(juce::jmin(240, r.getWidth()))
                                    .withSizeKeepingCentre(juce::jmin(240, r.getWidth()), QMUI::kBarH));
    }

    left.removeFromTop(8);
    displayHeaderArea = left.removeFromTop(QMUI::kHeadH);
    left.removeFromTop(5);

    displayRowArea = left.removeFromTop(QMUI::kCtrlH);
    {
        auto r = displayRowArea;
        r.removeFromLeft(kLeftLabelW);
        themeCombo.setBounds(r.removeFromLeft(kComboW));
    }

    left.removeFromTop(8);
    qualityHeaderArea = left.removeFromTop(QMUI::kHeadH);
    left.removeFromTop(5);

    osRowArea = left.removeFromTop(QMUI::kCtrlH);
    {
        auto r = osRowArea;
        r.removeFromLeft(kLeftLabelW);
        osModeCombo.setBounds(r.removeFromLeft(kComboW));
    }

    // ---- RIGHT COLUMN: LIMITER / CLIPPER ----
    limHeaderArea = right.removeFromTop(QMUI::kHeadH);
    limMeterArea = limHeaderArea.withLeft(limHeaderArea.getRight() - 170).reduced(0, 3);
    right.removeFromTop(8);

    const int gap = 10;

    limRow1 = right.removeFromTop(QMUI::kCtrlH);
    {
        auto r = limRow1;
        limEnableBtn.setBounds(r.removeFromLeft(56));
        r.removeFromLeft(gap);
        const int cw = (r.getWidth() - gap) / 2;
        limModeCombo.setBounds(r.removeFromLeft(cw));
        r.removeFromLeft(gap);
        limLookaheadCombo.setBounds(r);
    }
    right.removeFromTop(8);

    limRow2 = right.removeFromTop(QMUI::kCtrlH);
    {
        auto r = limRow2;
        limTpBtn.setBounds(r.removeFromLeft(98));
        r.removeFromLeft(gap);
        limAutoRelBtn.setBounds(r.removeFromLeft(90));
        r.removeFromLeft(gap);
        limLinkSlider.setBounds(r.withSizeKeepingCentre(r.getWidth(), QMUI::kBarH));
    }
    right.removeFromTop(8);

    limRow3 = right.removeFromTop(QMUI::kCtrlH);
    {
        auto r = limRow3;
        const int sw = (r.getWidth() - gap) / 2;
        limDriveSlider.setBounds(r.removeFromLeft(sw).withSizeKeepingCentre(sw, QMUI::kBarH));
        r.removeFromLeft(gap);
        limKneeSlider.setBounds(r.withSizeKeepingCentre(r.getWidth(), QMUI::kBarH));
    }
    right.removeFromTop(8);

    limRow4 = right.removeFromTop(QMUI::kCtrlH);
    {
        auto r = limRow4;
        const int sw = (r.getWidth() - gap) / 2;
        limReleaseSlider.setBounds(r.removeFromLeft(sw).withSizeKeepingCentre(sw, QMUI::kBarH));
        r.removeFromLeft(gap);
        limCeilingSlider.setBounds(r.withSizeKeepingCentre(r.getWidth(), QMUI::kBarH));
    }
    right.removeFromTop(10);

    limStatusArea = right.removeFromTop(20);
}

// ==========================================================================
void ConfigPanel::paint(juce::Graphics& g)
{
    QMUI::drawSectionHeader(g, "MORPH", morphHeaderArea, QMColors::accentMorph);
    QMUI::drawSectionHeader(g, "DISPLAY", displayHeaderArea, QMColors::accentFilter);
    QMUI::drawSectionHeader(g, "QUALITY", qualityHeaderArea, QMColors::accentOut);
    QMUI::drawSectionHeader(g, "LIMITER / CLIPPER", limHeaderArea, QMColors::accentOut);

    auto rowLabel = [&g](const juce::String& t, juce::Rectangle<int> row)
    {
        g.setColour(QMColors::textDim);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(t, row.getX(), row.getY(), kLeftLabelW - 6, row.getHeight(),
                   juce::Justification::centredLeft, false);
    };

    auto rowHint = [&g](const juce::String& t, juce::Rectangle<int> row)
    {
        const int x = kLeftLabelW + kComboW + 14;
        if (row.getWidth() <= x) return;
        g.setColour(QMColors::textDim.withAlpha(0.7f));
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText(t, row.getX() + x, row.getY(), row.getWidth() - x, row.getHeight(),
                   juce::Justification::centredLeft, false);
    };

    rowLabel("BLEND", morphRow1);
    rowHint("4-filter XY mix law", morphRow1);
    rowLabel("CUTOFF ALGO", morphRow2);
    rowHint("XY -> Cut/Res map", morphRow2);
    rowLabel("XY DEPTH", morphRow3);

    rowLabel("THEME", displayRowArea);
    rowHint("Display only", displayRowArea);

    rowLabel("OVERSAMPLING", osRowArea);
    rowHint("Auto aligns active OS", osRowArea);

    // ---- Inline GR Meter in LIMITER header ----
    if (!limMeterArea.isEmpty())
    {
        const auto m = limMeterArea.toFloat();
        g.setColour(QMColors::well);
        g.fillRoundedRectangle(m, 3.0f);
        g.setColour(QMColors::panelLine.withAlpha(0.55f));
        g.drawRoundedRectangle(m, 3.0f, 1.0f);

        const float normGr = juce::jlimit(0.0f, 1.0f, -displayedGrDb / 24.0f);
        if (normGr > 0.002f)
        {
            const float bw = normGr * (m.getWidth() - 2.0f);
            juce::Rectangle<float> bar(m.getRight() - 1.0f - bw, m.getY() + 1.0f, bw, m.getHeight() - 2.0f);
            g.setColour(QMColors::accentOut.withAlpha(0.9f));
            g.fillRoundedRectangle(bar, 2.0f);
        }

        g.setColour(QMColors::text.withAlpha(0.85f));
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        g.drawText("GR " + juce::String(displayedGrDb, 1) + " dB",
                   limMeterArea.reduced(4, 0), juce::Justification::centredLeft, false);
    }

    // ---- Live Latency / PDC Status ----
    if (!limStatusArea.isEmpty())
    {
        const int osLat = processor.getOsLatencySamples();
        const int limLat = processor.getLimiterLatencySamples();
        const int totalLat = osLat + limLat;
        g.setColour(QMColors::textDim.withAlpha(0.8f));
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText("Latency: " + juce::String(totalLat) + " smp (OS "
                       + juce::String(osLat) + " + Lim " + juce::String(limLat) + ")",
                   limStatusArea, juce::Justification::centredLeft, false);
    }

    // ---- Info footer ----
    if (!infoArea.isEmpty())
    {
        auto r = infoArea;
        g.setColour(QMColors::panelLine.withAlpha(0.4f));
        g.fillRect(r.getX(), r.getY(), r.getWidth(), 1);
        r.removeFromTop(6);

        g.setColour(QMColors::text.withAlpha(0.85f));
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText("Quad-Morph Filter  V" QUADMORPH_VERSION "   /   OTODESK",
                   r.getX(), r.getY(), r.getWidth(), 14, juce::Justification::centredLeft, false);

        r.removeFromTop(15);
        g.setColour(QMColors::textDim.withAlpha(0.8f));
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText("28 filter models  /  ADAA1 clipper + true-peak limiter  /  5 LFOs  /  envelope follower",
                   r.getX(), r.getY(), r.getWidth(), 13, juce::Justification::centredLeft, false);
    }
}
