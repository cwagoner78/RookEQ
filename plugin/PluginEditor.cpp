#include "plugin/PluginEditor.h"
#include "plugin/ProblemReportDialog.h"
#include "plugin/RookEQFonts.h"
#include "plugin/ValueFormat.h"

#include <array>
#include <cstring>

namespace
{
    struct Fnv1aFold
    {
        std::uint64_t fp = 1469598103934665603ull;

        void bits (std::uint64_t b) noexcept
        {
            fp ^= b;
            fp *= 1099511628211ull;
        }

        void real (double d) noexcept
        {
            std::uint64_t b;
            std::memcpy (&b, &d, sizeof (b));
            bits (b);
        }
    };

    constexpr double kMinF = rookeq::curve::kMinF;
    constexpr double kMaxF = rookeq::curve::kMaxF;
    constexpr float kHandleRadius = 6.0f;
    constexpr float kHandleHitRadius = float (rookeq::curve::kHandleHitRadiusPx);
    constexpr float kOverlapCycleTolerance = 2.0f;
    constexpr float kTagListenGlyphSide = 12.9f;
    constexpr float kTagPowerGlyphSide = 9.1f;

    // Must stay in the same order as the shape control's list.
    const char* const kShapeNames[8] = { "Bell", "Low Shelf", "High Shelf", "Tilt Shelf",
                                         "Notch", "Band Pass", "Low Cut", "High Cut" };
    const char* const kShapeHints[8] = {
        "Boosts or cuts around the selected frequency",
        "Boosts or cuts frequencies below the selected frequency",
        "Boosts or cuts frequencies above the selected frequency",
        "Tilts low and high frequencies in opposite directions around the selected frequency",
        "Removes a narrow range around the selected frequency",
        "Keeps a range around the selected frequency and removes frequencies outside it",
        "Removes frequencies below the selected frequency",
        "Removes frequencies above the selected frequency"
    };
    constexpr int kShapePickerOrder[8] = { 1, 0, 3, 2, 6, 5, 4, 7 };

    const char* const kRookCrestSvgPath =
            "M 959.525,883.658 C 959.525,884.811 959.643,885.170 959.831,885.343 "
            "C 960.044,885.539 960.774,885.495 961.187,885.511 L 973.183,885.957 "
            "L 1069.928,885.693 L 1158.043,885.293 L 1157.379,867.436 L 1151.171,858.087 "
            "L 1108.844,794.981 L 1108.688,777.146 L 960.029,776.984 L 959.968,753.080 "
            "L 1104.391,753.206 C 1105.312,753.131 1105.680,752.669 1105.777,752.287 "
            "C 1105.936,751.656 1105.464,751.453 1104.961,751.042 L 1081.590,731.980 "
            "L 1071.445,670.531 L 1061.548,607.409 L 1044.883,503.918 L 1038.331,458.464 "
            "L 1078.383,458.443 L 1078.394,418.207 L 998.071,396.715 L 959.993,386.794 "
            "L 960.035,349.136 L 1046.852,371.560 L 1129.402,392.915 L 1129.414,261.853 "
            "L 1087.185,244.887 L 1087.135,318.339 L 1064.668,310.035 L 1009.201,288.794 "
            "L 1009.052,214.434 L 959.505,194.063 L 959.526,349.064 L 914.878,360.470 "
            "L 808.044,388.095 L 767.908,398.764 L 767.905,246.666 L 805.758,231.249 "
            "L 831.784,220.872 L 831.714,294.995 L 888.216,272.881 L 888.202,198.956 "
            "L 960.134,169.870 L 1031.588,198.910 L 1031.639,273.275 L 1054.346,282.391 "
            "C 1054.733,282.715 1055.379,282.756 1055.619,282.630 "
            "C 1055.854,282.506 1056.113,281.973 1055.943,281.382 L 1055.967,243.456 "
            "L 1088.237,220.597 L 1144.795,243.519 L 1152.048,246.727 L 1152.224,398.966 "
            "L 1102.788,430.683 L 1102.726,470.100 L 1066.519,486.452 L 1072.656,525.407 "
            "L 1082.111,583.174 L 1098.985,689.669 L 1104.000,718.905 L 1125.594,736.656 "
            "L 1133.435,743.969 L 1133.370,787.787 L 1161.202,828.811 L 1182.454,860.196 "
            "L 1182.513,885.428 L 1182.556,909.085 C 1182.557,909.554 1182.137,910.164 "
            "1181.721,910.163 L 1142.964,910.075 L 999.859,909.940 L 771.349,910.017 "
            "L 737.515,910.174 L 737.472,860.576 L 749.354,843.016 L 786.095,788.530 "
            "L 786.260,744.123 C 786.267,742.287 789.003,741.479 789.873,740.272 "
            "L 810.986,723.341 C 812.796,721.889 814.326,720.663 815.878,718.627 "
            "L 845.660,533.035 L 853.042,485.973 L 817.763,470.091 L 817.748,432.895 "
            "C 818.808,428.003 822.396,424.815 827.157,423.338 L 876.646,409.961 "
            "L 959.406,387.667 L 959.450,752.241 L 935.336,758.584 L 900.884,767.846 "
            "L 842.149,783.731 C 841.238,783.977 841.596,784.625 841.871,784.669 "
            "L 843.292,784.896 L 959.502,784.971 L 959.525,883.658 Z";

    constexpr double kTagGap = rookeq::curve::kTagGapPx;

    constexpr int kMinW = 1040, kMinH = 560, kMaxW = 2600, kMaxH = 1600;
    constexpr int kGridTop = 41, kGridGap = 3, kGridRow = 35;
    constexpr int kBandColumns = 6, kFilterColumns = 4;
    constexpr int gridWidth (int columns, int cell)
    {
        return columns * cell + (columns - 1) * kGridGap;
    }
    constexpr std::array<int, 6> kInterfaceScales { 75, 100, 125, 150, 175, 200 };

    juce::Colour activeText (const rookeq::Theme& theme)
    {
        return theme.accent.interpolatedWith (juce::Colours::white, 0.48f);
    }

    void buttonFeedback (juce::Graphics& g, juce::Rectangle<float> bounds, bool hover, bool down)
    {
        if (! hover && ! down) return;
        g.setColour (juce::Colours::white.withAlpha (down ? 0.10f : 0.045f));
        g.fillRoundedRectangle (bounds, 3.0f);
    }

    int normaliseInterfaceScale (int requested) noexcept
    {
        int nearest = kInterfaceScales.front();
        for (const int candidate : kInterfaceScales)
            if (std::abs (candidate - requested) < std::abs (nearest - requested))
                nearest = candidate;
        return nearest;
    }
    constexpr int kGainBoxW = 54, kGainBoxH = 17;
    constexpr int kRailGroupW = 101;
    constexpr int kRailW = kRailGroupW * 2;

    constexpr int kCurveChromePx = kRailW + 2 * 2;
    static_assert (2 * (kMaxW - kCurveChromePx) * 10 < (1 << rookeq::spectrum::kMinOrder) * 74,
                   "kMaxW now admits a curve wide enough that an interpolation edge at "
                   "Nyquist resolves to index bins-2. Spectrum.h's at() clamps stop being "
                   "unreachable constants - gate them before raising this.");

    using rookeq::curve::kManualRangeLadder;
    constexpr int kTimerHz = 60;
    constexpr int ticksFor (double seconds) { return int (seconds * kTimerHz + 0.5); }
    constexpr int kCopyFeedbackTicks = ticksFor (0.5);

    constexpr float kMeterFloorDb = float (rookeq::curve::kMeterFloorDb);
    constexpr float kMeterFallDbPerSecond = 45.0f;
    constexpr float kMeterFallPerTick = kMeterFallDbPerSecond / float (kTimerHz);

    const double kFadeInStep  = rookeq::curve::fadeStepPerTick (rookeq::curve::kFadeInSeconds,
                                                                double (kTimerHz));
    const double kFadeOutStep = rookeq::curve::fadeStepPerTick (rookeq::curve::kFadeOutSeconds,
                                                                double (kTimerHz));
    const double kTagFadeInStep  = rookeq::curve::fadeStepPerTick (rookeq::curve::kTagFadeInSeconds,
                                                                    double (kTimerHz));
    const double kTagFadeOutStep = rookeq::curve::fadeStepPerTick (rookeq::curve::kTagFadeOutSeconds,
                                                                    double (kTimerHz));

    double fadeTick (double alpha, double target)
    {
        return rookeq::curve::fadeToward (alpha, target, kFadeInStep, kFadeOutStep);
    }

    constexpr double kDimAlpha = 0.35;

    constexpr float kCurveDarkAlpha = 0.15f;

    const double kRangeGlideAlpha = 1.0 - std::exp (-1.0 / (double (kTimerHz) * 0.15));
    using rookeq::curve::kNumManualRanges;

    double fToX (double f, juce::Rectangle<int> a, double warp)
    {
        return rookeq::curve::fToX (f, a.getX(), a.getWidth(), warp);
    }
    double xToF (double x, juce::Rectangle<int> a, double warp)
    {
        return rookeq::curve::xToF (x, a.getX(), a.getWidth(), warp);
    }
    double dbToY (double db, juce::Rectangle<int> a, double rangeDb)
    {
        return rookeq::curve::dbToY (db, a.getY(), a.getHeight(), rangeDb);
    }
    double yToDb (double y, juce::Rectangle<int> a, double rangeDb)
    {
        return rookeq::curve::yToDb (y, a.getY(), a.getHeight(), rangeDb);
    }

    double gridStepDb (double rangeDb)
    {
        for (double s : { 1.0, 2.0, 3.0, 6.0, 12.0, 24.0 })
            if (rangeDb / s <= 4.5)
                return s;
        return 24.0;
    }
}

RookEQEditor::RookEQEditor (RookEQProcessor& p)
    : RookEQEditor (p, themePreferenceSettingsFile())
{
   #if JUCE_WINDOWS
    updates = &p.updateChecker();
   #endif
}

RookEQEditor::RookEQEditor (RookEQProcessor& p, const juce::File& preferences)
    : AudioProcessorEditor (&p), processorRef (p), themePreferenceFile (preferences)
{
    setLookAndFeel (&lookAndFeel);

    crestPath = juce::Drawable::parseSVGPath (kRookCrestSvgPath);

    auto& s = processorRef.state();

    bypass.icon = rookeq::Icon::power;
    bypass.setClickingTogglesState (true);
    bypass.setTooltip ("Bypass");
    addAndMakeVisible (bypass);
    bypassAtt = std::make_unique<ButtonAttach> (s, "bypass", bypass);

    linearPhase.text = "LIN PHASE";
    linearPhase.labelHeight = 12.0f;
    linearPhase.setClickingTogglesState (true);
    linearPhase.setTooltip ("Off adds no latency. Linear phase adds delay. Your host may briefly interrupt playback when switching.");
    linearPhaseAtt = std::make_unique<ButtonAttach> (s, "linearPhase", linearPhase);

    saturationStyle.addItemList (s.getParameter ("saturationStyle")->getAllValueStrings(), 1);
    saturationStyle.setTooltip ("Round adds body. Warm fills out the low mids. Edge adds midrange definition. Active styles add 78 samples of delay.");
    saturationStyleAtt = std::make_unique<ComboAttach> (s, "saturationStyle", saturationStyle);
    saturationDrive.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    saturationDrive.getProperties().set ("rk_compactDyn", true);
    saturationDrive.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 22);
    saturationDrive.setTooltip ("Drive and blend a filtered copy before output trim. At 0 dB the signal stays clean. Off removes the added delay.");
    saturationDrive.setDoubleClickReturnValue (true, 0.0);
    saturationDrive.onDragStart = [this] { globalDragParam[2] = "saturationDrive"; };
    saturationDrive.onDragEnd = [this] { globalDragParam[2].clear(); };
    saturationDriveAtt = std::make_unique<SliderAttach> (s, "saturationDrive", saturationDrive);

    {
        static const char* const kModeText[3] = { "LR", "M", "S" };
        static const char* const kModeTip[3]  = {
            "LR - edit the stereo curve", "Mid - edit the mid curve", "Side - edit the side curve"
        };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = modeButtons[size_t (i)];
            b.text = kModeText[i];
            b.setClickingTogglesState (false);
            b.setTooltip (kModeTip[i]);
            b.onClick = [this, i] { setEditorViewMode (i); };
            addAndMakeVisible (b);
        }
        monoTag.text = "MONO";
        monoTag.setToggleState (true, juce::dontSendNotification);
        monoTag.setInterceptsMouseClicks (false, false);
        monoTag.setTooltip ("Mono input - mid and side need two channels");
        addChildComponent (monoTag);
    }

    analyzerPanel.onToggle.setTooltip ("Show the output spectrum");
    analyzerPanel.onToggle.onClick = [this]
    {
        if (storeWindowState)
            processorRef.analyzerOn = analyzerPanel.onToggle.getToggleState() ? 1 : 0;
        if (! analyzerPanel.onToggle.getToggleState())
            resetAnalyzer();
        analyzerLayer.repaint();
    };

    analyzerSource.addItemList ({ "Post", "Pre", "Pre + Post", "Sidechain" }, 1);
    analyzerSource.setTooltip ("Spectrum source: processed output, trimmed input, comparison, or external sidechain");
    analyzerSource.onChange = [this]
    {
        if (storeWindowState)
            processorRef.analyzerSource = analyzerSource.getSelectedItemIndex();
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
        resetAnalyzer();
    };
    analyzerPanel.addAndMakeVisible (analyzerSource);

    analyzerFreeze.setTooltip ("Freeze the visible spectrum traces");
    analyzerFreeze.onClick = [this]
    {
        if (analyzerFreeze.getToggleState() && ! analyzerHasFrame)
            analyzerFreeze.setToggleState (false, juce::dontSendNotification);
    };
    analyzerPanel.addAndMakeVisible (analyzerFreeze);

    for (int i = 0; i < rookeq::spectrum::kNumSizes; ++i)
        analyzerBlock.addItem (juce::String (rookeq::spectrum::sizeForIndex (i)), i + 1);
    analyzerBlock.setTooltip ("FFT block size - larger resolves lower frequencies, but lags more");
    analyzerBlock.onChange = [this]
    {
        if (storeWindowState)
            processorRef.analyzerBlock = analyzerBlock.getSelectedItemIndex();
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
    };
    analyzerPanel.addAndMakeVisible (analyzerBlock);

    analyzerSmooth.addItemList ({ "Off", "1/12", "1/6", "1/3" }, 1);
    analyzerSmooth.setTooltip ("Spectral smoothing, in octaves");
    analyzerSmooth.onChange = [this]
    {
        if (storeWindowState)
            processorRef.analyzerSmooth = analyzerSmooth.getSelectedItemIndex();
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
    };
    analyzerPanel.addAndMakeVisible (analyzerSmooth);

    analyzerSpeed.addItemList ({ "Slow", "Med", "Fast" }, 1);
    analyzerSpeed.setTooltip ("How settled the display is - averaging and fall speed");
    analyzerSpeed.onChange = [this]
    {
        if (storeWindowState)
            processorRef.analyzerSpeed = analyzerSpeed.getSelectedItemIndex();
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
        ROOKEQ_LOG (processorRef.diagnostics(),
            juce::String ("analyzer speed -> ") + analyzerSpeed.getText()
                + " (average "
                + juce::String (rookeq::spectrum::averagingSeconds (
                                    analyzerSpeed.getSelectedItemIndex()), 2)
                + " s)", {});
    };
    analyzerPanel.addAndMakeVisible (analyzerSpeed);

    analyzerHold.setTooltip ("Keep a per-frequency peak line");
    auto clearHold = [this]
    {
        for (auto& h : analyzerHoldDb)
            h = rookeq::spectrum::kSilentDb;
        for (auto& h : analyzerHoldDisplayDb)
            h = rookeq::spectrum::kSilentDb;
        for (auto& d : analyzerHoldDwell)
            d = 0;
    };
    analyzerHold.onClick = [this, clearHold]
    {
        if (storeWindowState)
            processorRef.analyzerHold = analyzerHold.getToggleState() ? 1 : 0;
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
        clearHold();
    };
    analyzerPanel.addAndMakeVisible (analyzerHold);

    rangeBox.addItemList ({ juce::String::fromUTF8 ("\xc2\xb1") + "30 dB",
                            juce::String::fromUTF8 ("\xc2\xb1") + "12 dB",
                            juce::String::fromUTF8 ("\xc2\xb1") + "6 dB",
                            juce::String::fromUTF8 ("\xc2\xb1") + "3 dB",
                            juce::String::fromUTF8 ("\xc2\xb1") + "18 dB" }, 1);
    rangeBox.setTooltip ("Curve's vertical range, +/- dB");

    for (int i = 0; i < rookeq::kNumThemes; ++i)
        themeBox.addItem (rookeq::themeName (i), i + 1);
    themeBox.setTooltip ("Theme");
    themeBox.onChange = [this] { chooseTheme (themeBox.getSelectedItemIndex()); };
    addChildComponent (themeBox);
    for (const int percent : kInterfaceScales)
        scaleBox.addItem (juce::String (percent) + "%", percent);
    scaleBox.setTooltip ("Interface scale");
    scaleBox.onChange = [this]
    {
        if (scaleBox.getSelectedId() > 0)
            setInterfaceScalePercent (scaleBox.getSelectedId());
    };
    addChildComponent (scaleBox);
    rangeBox.onChange = [this]
    {
        if (storeWindowState)
            processorRef.editorRangeStep = rangeBox.getSelectedItemIndex();
    };
    addAndMakeVisible (rangeBox);

    analyzerHoldTime.addItemList ({ "1s", "3s", "5s", juce::String::fromUTF8 ("\xe2\x88\x9e") }, 1);
    analyzerHoldTime.setTooltip ("How long a peak is held before it falls");
    analyzerHoldTime.onChange = [this, clearHold]
    {
        if (storeWindowState)
            processorRef.analyzerHoldTime = analyzerHoldTime.getSelectedItemIndex();
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
        clearHold();
    };
    analyzerPanel.addAndMakeVisible (analyzerHoldTime);

    analyzerPanel.owner = this;

    auto setupPanelLabel = [this] (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (rookeq::bodyFont (12.0f));
        l.setJustificationType (juce::Justification::centredLeft);
        l.setInterceptsMouseClicks (false, false);
        analyzerPanel.addAndMakeVisible (l);
    };
    setupPanelLabel (analyzerPanel.blockLab, "Block");
    setupPanelLabel (analyzerPanel.sourceLab, "Source");
    setupPanelLabel (analyzerPanel.smoothLab, "Smooth");
    setupPanelLabel (analyzerPanel.speedLab, "Speed");

    analyzerPanel.title.setText ("Analyzer Settings", juce::dontSendNotification);
    analyzerPanel.title.setFont (rookeq::bodyFont (13.0f).boldened());
    analyzerPanel.title.setInterceptsMouseClicks (false, false);
    analyzerPanel.addAndMakeVisible (analyzerPanel.title);

    analyzerPanel.closeBtn.setTooltip ("Close");
    analyzerPanel.closeBtn.onClick = [this] { analyzerPanelWanted = false; };
    analyzerPanel.addAndMakeVisible (analyzerPanel.closeBtn);
    analyzerPanel.addAndMakeVisible (analyzerPanel.onToggle);

    addChildComponent (analyzerPanel);

    updateLink.setButtonText ("Update available");
    updateLink.setTitle ("View the latest Rook EQ release");
    updateLink.setURL (rookeq::UpdateChecker::releasePage());
    updateLink.setFont (rookeq::bodyFont (12.0f), false);

    settingsButton.icon = rookeq::Icon::settings;
    settingsButton.setClickingTogglesState (false);
    settingsButton.setTooltip ("Settings");
    settingsButton.onClick = [this] { showSettingsMenu(); };

    previousPresetButton.icon = rookeq::Icon::arrowLeft;
    previousPresetButton.consoleEdge = IconButton::ConsoleEdge::left;
    previousPresetButton.setTooltip ("Previous preset");
    previousPresetButton.onClick = [this] { browsePreset (-1); };
    addAndMakeVisible (previousPresetButton);

    nextPresetButton.icon = rookeq::Icon::arrowRight;
    nextPresetButton.consoleEdge = IconButton::ConsoleEdge::right;
    nextPresetButton.setTooltip ("Next preset");
    nextPresetButton.onClick = [this] { browsePreset (1); };
    addAndMakeVisible (nextPresetButton);

    presetBtn.setClickingTogglesState (false);
    presetBtn.consoleCentre = true;
    presetBtn.setTooltip ("Preset menu");
    presetBtn.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetBtn);

    resetButton.icon = rookeq::Icon::reset;
    resetButton.setClickingTogglesState (false);
    resetButton.setTooltip ("Reset All Parameters");
    resetButton.onClick = [this] { resetAllParameters(); };
    addAndMakeVisible (resetButton);

    undoButton.setTooltip ("Undo the last Rook EQ edit");
    redoButton.setTooltip ("Redo the last undone Rook EQ edit");
    undoButton.icon = rookeq::Icon::undo;
    redoButton.icon = rookeq::Icon::redo;
    undoButton.setEnabled (false);
    redoButton.setEnabled (false);
    undoButton.setAlpha (0.30f);
    redoButton.setAlpha (0.30f);
    undoButton.onClick = [this] { processorRef.undo(); };
    redoButton.onClick = [this] { processorRef.redo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);

    comparisonAButton.text = "A";
    copyComparisonButton.icon = rookeq::Icon::arrowRight;
    comparisonBButton.text = "B";
    comparisonAButton.consoleEdge = IconButton::ConsoleEdge::left;
    copyComparisonButton.consoleEdge = IconButton::ConsoleEdge::middle;
    comparisonBButton.consoleEdge = IconButton::ConsoleEdge::right;
    comparisonAButton.setTooltip ("Recall comparison A");
    copyComparisonButton.setTooltip ("Copy A to B");
    comparisonBButton.setTooltip ("Recall comparison B");
    comparisonAButton.onClick = [this]
    {
        processorRef.selectComparisonSlot (RookEQProcessor::ComparisonSlot::a);
    };
    comparisonBButton.onClick = [this]
    {
        processorRef.selectComparisonSlot (RookEQProcessor::ComparisonSlot::b);
    };
    copyComparisonButton.onClick = [this]
    {
        processorRef.copyComparisonAtoB();
        copyFeedbackTicks = kCopyFeedbackTicks;
        copyComparisonButton.feedbackAlpha = 1.0f;
        comparisonBButton.feedbackAlpha = 1.0f;
        copyComparisonButton.repaint();
        comparisonBButton.repaint();
    };
    addAndMakeVisible (comparisonAButton);
    addAndMakeVisible (copyComparisonButton);
    addAndMakeVisible (comparisonBButton);

    auto setupGain = [this] (juce::Slider& sl, juce::Label& lab, const juce::String& text,
                             int rail, const juce::String& paramId, const juce::String& tip)
    {
        sl.setTooltip (tip);
        sl.getProperties().set ("rk_rail", true);
        lab.setText (text, juce::dontSendNotification);
        lab.setFont (rookeq::bodyFont (12.0f));
        lab.setJustificationType (juce::Justification::centred);
        lab.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
        addAndMakeVisible (lab);
        sl.setSliderStyle (juce::Slider::LinearVertical);
        sl.setTextBoxStyle (juce::Slider::TextBoxBelow, false, kGainBoxW, kGainBoxH);
        sl.setDoubleClickReturnValue (true, 0.0);
        sl.setSliderSnapsToMousePosition (false);
        sl.addMouseListener (&meterClickListener, false);
        sl.onDragStart = [this, rail, paramId] { globalDragParam[(size_t) rail] = paramId; };
        sl.onDragEnd   = [this, rail]          { globalDragParam[(size_t) rail].clear(); };
        addAndMakeVisible (sl);
    };
    setupGain (inGain, inLabel, "In", 0, "ingain", "Input trim");
    setupGain (outGain, outLabel, "Out", 1, "outgain", "Output trim");
    inAtt  = std::make_unique<SliderAttach> (s, "ingain", inGain);
    outAtt = std::make_unique<SliderAttach> (s, "outgain", outGain);

    tag.owner = this;

    tag.dynExpandBtn.dynamicsGlyph = true;
    tag.dynExpandBtn.setTooltip ("Show this band's dynamics controls");
    tag.dynExpandBtn.onClick = [this]
    {
        tag.dynExpanded = ! tag.dynExpanded;
    };
    tag.addAndMakeVisible (tag.dynExpandBtn);

    tag.listenBtn.setTooltip ("Hold to hear this band. Drag sideways to sweep it.");
    tag.listenBtn.addMouseListener (&listenHoldListener, false);
    tag.listenBtn.onKeyboardHold = [this] (bool held)
    {
        if (held) startBandListen (float (tag.listenBtn.getScreenBounds().getCentreX()));
        else listenReleased();
    };
    tag.addAndMakeVisible (tag.listenBtn);

    tag.dynOnBtn.setClickingTogglesState (true);
    tag.dynOnBtn.icon = rookeq::Icon::power;
    tag.dynOnBtn.setTooltip ("Turn this band's dynamics on or off");
    tag.addAndMakeVisible (tag.dynOnBtn);

    tag.dynAuditionBtn.getProperties().set ("rk_displayFont", true);
    tag.dynAuditionBtn.setTooltip ("Listen to the sidechain input. Hold to audition.");
    tag.dynAuditionBtn.addMouseListener (&auditionHoldListener, false);
    tag.dynAuditionBtn.onKeyboardHold = [this] (bool held)
    {
        processorRef.auditionBand.store (held && tag.dynAuditionBtn.isEnabled() ? tag.shownBand : -1,
                                        std::memory_order_relaxed);
    };
    tag.addAndMakeVisible (tag.dynAuditionBtn);

    tag.dynExternal.setClickingTogglesState (true);
    tag.dynExternal.getProperties().set ("rk_displayFont", true);
    tag.dynExternal.setTooltip ("Use the external sidechain detector. The label reports host bus and signal status");
    tag.addAndMakeVisible (tag.dynExternal);

    tag.dynMeter.thresholdSlider = &tag.dynThreshold;
    tag.dynMeter.setTitle ("Dynamics threshold");
    tag.dynMeter.setWantsKeyboardFocus (true);
    tag.dynMeter.setTooltip ("Drag to set Threshold - the level the sidechain must exceed to react");
    tag.dynMeter.setPaintingIsUnclipped (true);
    tag.dynMeter.onDragStart = [this]
    {
        tagDrag = { &tag.dynThreshold, tag.shownBand, "dynthresh" };
        if (auto* p = bandParam (tagDrag.band, "dynthresh"))
            p->beginChangeGesture();
    };
    tag.dynMeter.onDragEnd = [this]
    {
        if (tagDrag.slider == &tag.dynThreshold)
            endFieldGesture (tagDrag);
    };
    tag.addAndMakeVisible (tag.dynMeter);

    auto setupSmallDynKnob = [this] (juce::Slider& sl, const char* param, juce::Label& lab,
                                     const juce::String& caption, const juce::String& suffix,
                                     const juce::String& tip)
    {
        sl.setTooltip (tip);
        sl.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        sl.getProperties().set ("rk_compactDyn", true);
        sl.setTextBoxStyle (juce::Slider::TextBoxAbove, false, 52, 17);
        sl.setTextValueSuffix (suffix);
        sl.setMouseDragSensitivity (420);
        sl.setVelocityBasedMode (false);
        if (auto* rp = bandParam (0, param))
            sl.setDoubleClickReturnValue (true, double (rp->convertFrom0to1 (rp->getDefaultValue())));
        sl.setScrollWheelEnabled (true);
        trackFieldGesture (tagDrag, sl, tag.shownBand, param);
        tag.addAndMakeVisible (sl);

        lab.setText (caption, juce::dontSendNotification);
        lab.setJustificationType (juce::Justification::centred);
        lab.setFont (rookeq::bodyFont (10.5f));
        lab.setInterceptsMouseClicks (false, false);
        tag.addAndMakeVisible (lab);
    };
    setupSmallDynKnob (tag.dynAttack,  "dynattack",  tag.dynAttackLab,  "ATTACK", "",
                       "How fast the gain change engages, in ms");
    setupSmallDynKnob (tag.dynRelease, "dynrelease", tag.dynReleaseLab, "RELEASE", "",
                       "How fast the gain change relaxes back, in ms");

    auto setupDynValue = [this] (juce::Label& label, const juce::String& tooltip)
    {
        label.setFont (rookeq::numericFont (12.0f));
        label.setBorderSize ({ 1, 5, 1, 1 });
        label.setJustificationType (juce::Justification::centredLeft);
        label.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.78f));
        label.setInterceptsMouseClicks (false, false);
        label.setTooltip (tooltip);
        tag.addAndMakeVisible (label);
    };
    setupDynValue (tag.dynMaxValue, "Maximum gain configured for this dynamic band");
    setupDynValue (tag.dynNowValue, "Current gain being applied by this dynamic band");
    setupDynValue (tag.dynThresholdValue, "Detector threshold in dBFS");

    tag.onBodyClick = [this]
    {
        if (shapePickerOpen) { closeShapePicker(); return; }
        if (slopePickerOpen) { closeSlopePicker(); return; }
        if (tag.shownBand >= 0)
            selectedBand = tag.shownBand;
    };
    addChildComponent (tag);

    bandOverview.owner = this;
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        auto& button = bandOverview.buttons[size_t (i)];
        button.onClick = [this, i] { selectBandFromOverview (i); };
    }
    addAndMakeVisible (bandOverview);

    {
        panel.owner = this;

        panel.shape.addItemList (juce::StringArray (kShapeNames, 8), 1);
        panel.addChildComponent (panel.shape);

        panel.shapeBtn.setTitle ("Filter type");
        panel.shapeBtn.setDescription ("Choose the selected band's filter type");
        panel.shapeBtn.setTooltip ("Choose filter type");
        panel.shapeBtn.onClick = [this]
        {
            openShapePicker (panel.shapeBtn.getScreenBounds(), panel.shape.getSelectedItemIndex(),
                            theme().accent,
                            [this] (int idx) { panel.shape.setSelectedItemIndex (idx, juce::sendNotificationSync); });
        };
        panel.addChildComponent (panel.shapeBtn);

        static const char* const kFilterLabels[8] = { "LS", "Bell", "Tilt", "HS",
                                                       "HP", "BP", "Notch", "LP" };
        for (int slot = 0; slot < 8; ++slot)
        {
            const int shapeIdx = kShapePickerOrder[slot];
            auto& button = panel.filterButtons[size_t (slot)];
            button.shape = rookeq::Shape (shapeIdx);
            button.shortLabel = kFilterLabels[slot];
            button.setTitle (kShapeNames[shapeIdx]);
            button.setDescription ("Select the " + juce::String (kShapeNames[shapeIdx]) + " filter type");
            button.setTooltip (juce::String (kShapeNames[shapeIdx]) + ": " + kShapeHints[shapeIdx]);
            button.setClickingTogglesState (false);
            button.onClick = [this, shapeIdx]
            {
                panel.shape.setSelectedItemIndex (shapeIdx, juce::sendNotificationSync);
            };
            button.setExplicitFocusOrder (slot + 1);
            panel.addAndMakeVisible (button);
        }

        panel.slopeBtn.setTooltip ("Filter slope");
        panel.slopeBtn.setClickingTogglesState (false);
        panel.slopeBtn.getProperties().set ("rk_numericFont", true);
        panel.slopeBtn.onClick = [this]
        {
            if (panel.shownBand < 0)
                return;
            const rookeq::Band b = bandFromParams (panel.shownBand);
            openSlopePicker (panel.slopeBtn.getScreenBounds(),
                            int (b.slopeDbPerOct), theme().accent,
                            [this] (int dbPerOct)
                            {
                                setBandParamAsGesture (panel.shownBand, "slope", double (dbPerOct));
                            });
        };
        panel.addChildComponent (panel.slopeBtn);

        panel.modeBox.addItemList ({ "LR (Stereo)", "Mid", "Side" }, 1);
        panel.modeBox.setTooltip ("Graph view and placement for new bands. Existing bands keep their placement.");
        panel.modeBox.onChange = [this]
        {
            if (panel.modeBox.getSelectedItemIndex() >= 0)
                setEditorViewMode (panel.modeBox.getSelectedItemIndex());
        };
        panel.addAndMakeVisible (panel.modeBox);

        for (int slope = 6; slope <= 96; slope += 6)
            panel.slopeBox.addItem (juce::String (slope) + " dB/oct", slope / 6);
        panel.slopeBox.setTextWhenNothingSelected ("--");
        panel.slopeBox.setTooltip ("Filter slope");
        panel.slopeBox.onChange = [this]
        {
            if (panel.active && panel.shownBand >= 0 && panel.slopeBox.isEnabled()
                && panel.slopeBox.getSelectedId() > 0)
                setBandParamAsGesture (panel.shownBand, "slope",
                                       double (panel.slopeBox.getSelectedId() * 6));
        };
        panel.addAndMakeVisible (panel.slopeBox);

        auto setupPanelKnob = [this] (juce::Slider& sl, const char* param,
                                      const juce::String& suffix,
                                      const juce::String& tip = {})
        {
            if (! tip.isEmpty())
                sl.setTooltip (tip);
            sl.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            sl.getProperties().set ("rk_consoleKnob", true);
            sl.getProperties().set ("rk_parameter", param);
            sl.setTextBoxStyle (juce::Slider::TextBoxAbove, false, 54, 16);
            sl.setTextValueSuffix ({});
            sl.textFromValueFunction = [this, &sl, suffix] (double v)
            {
                if (! panel.active || ! sl.isEnabled())
                    return juce::String ("--");
                const int dp = sl.getNumDecimalPlacesToDisplay();
                return (dp > 0 ? juce::String (v, dp)
                               : juce::String (juce::roundToInt (v))) + suffix;
            };
            sl.setMouseDragSensitivity (420);
            sl.setVelocityBasedMode (false);
            // Frequency has a different default per band, so it cannot use one slider default.
            if (auto* rp = bandParam (0, param))
                sl.setDoubleClickReturnValue (juce::String (param) != "freq",
                                              double (rp->convertFrom0to1 (rp->getDefaultValue())));
            sl.setScrollWheelEnabled (true);
            trackFieldGesture (panelDrag, sl, panel.shownBand, param);
            sl.updateText();
            panel.addAndMakeVisible (sl);
        };
        setupPanelKnob (panel.freq, "freq", " Hz", "Frequency");
        setupPanelKnob (panel.gain, "gain", " dB", "Gain");
        setupPanelKnob (panel.q,    "q",    "",    "Resonance/width");
        panel.freq.setExplicitFocusOrder (9);
        panel.gain.setExplicitFocusOrder (10);
        panel.q.setExplicitFocusOrder (11);
        panel.modeBox.setExplicitFocusOrder (12);
        panel.slopeBox.setExplicitFocusOrder (13);
        saturationStyle.setExplicitFocusOrder (14);
        saturationDrive.setExplicitFocusOrder (15);
        linearPhase.setExplicitFocusOrder (16);
        bypass.setExplicitFocusOrder (17);
        resetButton.setExplicitFocusOrder (18);
        settingsButton.setExplicitFocusOrder (19);

        auto setupPanelCaption = [this] (juce::Label& lab, const juce::String& text)
        {
            lab.setText (text, juce::dontSendNotification);
            lab.setJustificationType (juce::Justification::centred);
            lab.setFont (rookeq::bodyFont (11.0f));
            lab.setInterceptsMouseClicks (false, false);
            panel.addAndMakeVisible (lab);
        };
        setupPanelCaption (panel.filterLab, "FILTER TYPE");
        setupPanelCaption (panel.freqLab,   "FREQ");
        setupPanelCaption (panel.gainLab,   "GAIN");
        setupPanelCaption (panel.qLab,      "Q");
        setupPanelCaption (panel.modeLab,   "MODE");
        setupPanelCaption (panel.slopeLab,  "SLOPE");

        panel.deleteBtn.onClick = [this]
        {
            if (panel.shownBand < 0)
                return;
            setBandParamAsGesture (panel.shownBand, "on", bandIsOn (panel.shownBand) ? 0.0 : 1.0);
            rebuildDisplayDesigns();
            updateHandlePositions();
        };
        panel.deleteBtn.getProperties().set ("rk_bandPower", true);
        bandOverview.addAndMakeVisible (panel.deleteBtn);
        panel.addAndMakeVisible (saturationStyle);
        panel.addAndMakeVisible (saturationDrive);
        panel.addAndMakeVisible (linearPhase);
        panel.addAndMakeVisible (settingsButton);
        panel.addChildComponent (updateLink);
        bypass.text = "BYPASS";
        resetButton.text = "RESET";
        bypass.labelHeight = resetButton.labelHeight = 12.0f;
        panel.addAndMakeVisible (bypass);
        panel.addAndMakeVisible (resetButton);

        addAndMakeVisible (panel);
    }

    analyzerLayer.owner = this;
    curveStaticLayer.owner = this;
    analyzerLayer.setInterceptsMouseClicks (false, false);
    curveStaticLayer.setInterceptsMouseClicks (false, false);
    curveStaticLayer.setBufferedToImage (true);
    addAndMakeVisible (analyzerLayer);
    addAndMakeVisible (curveStaticLayer);
    curveStaticLayer.toFront (false);

    rangeBox.toFront (false);
    analyzerPanel.toFront (false);
    tag.toFront (false);

    // Parent pickers to the editor so they can extend beyond the band panel.
    addChildComponent (shapePicker);
    addChildComponent (slopePicker);

    hint.setInterceptsMouseClicks (false, false);
    addChildComponent (hint);
    addMouseListener (&hintListener, true);

    setResizable (true, true);
    interfaceScalePercent = normaliseInterfaceScale (processorRef.editorScalePercent.load());
    processorRef.editorScalePercent = interfaceScalePercent;
    scaleBox.setSelectedId (interfaceScalePercent, juce::dontSendNotification);
    const float scale = interfaceScale();
    setResizeLimits (juce::roundToInt (float (kMinW) * scale),
                     juce::roundToInt (float (kMinH) * scale),
                     juce::roundToInt (float (kMaxW) * scale),
                     juce::roundToInt (float (kMaxH) * scale));

    wantW = juce::jlimit (juce::roundToInt (float (kMinW) * scale),
                          juce::roundToInt (float (kMaxW) * scale),
                          processorRef.editorWidth.load());
    wantH = juce::jlimit (juce::roundToInt (float (kMinH) * scale),
                          juce::roundToInt (float (kMaxH) * scale),
                          processorRef.editorHeight.load());
    setSize (wantW, wantH);
    setEditorViewMode (juce::jlimit (0, 2, processorRef.editorView.load()));

    {
        preferredThemeId = readThemePreference (themePreferenceFile);
        editorThemeId = preferredThemeId >= 0 ? preferredThemeId
                                            : rookeq::clampThemeId (processorRef.themeId.load());
        processorRef.themeId = editorThemeId;
        themeBox.setSelectedItemIndex (editorThemeId, juce::dontSendNotification);
    }

    syncAnalyzerControls();
    rangeBox.setSelectedItemIndex (
        juce::jlimit (0, kNumManualRanges - 1, processorRef.editorRangeStep.load()),
        juce::dontSendNotification);
    analyzerBlockBuf.assign (size_t (rookeq::spectrum::kMaxSize), 0.0f);
    analyzerBlockBufRight.assign (size_t (rookeq::spectrum::kMaxSize), 0.0f);
    analyzerRe.assign (size_t (rookeq::spectrum::kMaxSize), 0.0);
    analyzerIm.assign (size_t (rookeq::spectrum::kMaxSize), 0.0);
    analyzerPower.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerPowerRight.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerAvgPower.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerBinDb.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerCompareBlockBuf.assign (size_t (rookeq::spectrum::kMaxSize), 0.0f);
    analyzerCompareBlockBufRight.assign (size_t (rookeq::spectrum::kMaxSize), 0.0f);
    analyzerComparePower.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerComparePowerRight.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerCompareAvgPower.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);
    analyzerCompareBinDb.assign (size_t (rookeq::spectrum::kMaxBins), 0.0);

    storeWindowState = true;

    rangeStep = juce::jlimit (0, kNumManualRanges - 1, rangeBox.getSelectedItemIndex());
    displayRangeDb = kManualRangeLadder[rangeStep];

    updateHandlePositions();
    refreshBandOverview();

    for (auto& h : handles)
        h.alpha = (h.live && ! h.modeHidden) ? (h.inView ? 1.0 : kDimAlpha) : 0.0;

    ROOKEQ_LOG (processorRef.diagnostics(),
        "editor open: stored " + juce::String (processorRef.editorWidth.load())
            + "x" + juce::String (processorRef.editorHeight.load())
            + ", asked for " + juce::String (wantW) + "x" + juce::String (wantH)
            + ", got " + juce::String (getWidth()) + "x" + juce::String (getHeight()), {});

    applyTheme();
    refreshPresetName();

    refreshPanel();

    const std::pair<juce::Component*, const char*> names[] = {
        { &linearPhase, "Linear phase EQ" },
        { &saturationStyle, "Output saturation" }, { &saturationDrive, "Saturation drive in dB" },
        { &bypass, "Bypass" }, { &settingsButton, "Settings" }, { &presetBtn, "Preset menu" },
        { &previousPresetButton, "Previous preset" }, { &nextPresetButton, "Next preset" },
        { &undoButton, "Undo" }, { &redoButton, "Redo" }, { &resetButton, "Reset all parameters" },
        { &comparisonAButton, "Comparison A" }, { &comparisonBButton, "Comparison B" },
        { &copyComparisonButton, "Copy A to B" }, { &panel.freq, "Frequency" },
        { &panel.gain, "Gain" }, { &panel.q, "Resonance Q" }, { &panel.modeBox, "Graph mode" },
        { &panel.slopeBox, "Filter slope" }, { &panel.deleteBtn, "Band enabled" },
        { &tag.dynExpandBtn, "Dynamics controls" }, { &tag.listenBtn, "Band listen" },
        { &tag.dynOnBtn, "Dynamics enabled" }, { &tag.dynAuditionBtn, "Detector input listen" },
        { &tag.dynExternal, "External sidechain" }, { &tag.dynAttack, "Attack in milliseconds" },
        { &tag.dynRelease, "Release in milliseconds" }, { &tag.dynThreshold, "Threshold in dBFS" },
        { &inGain, "Input gain" }, { &outGain, "Output gain" }, { &rangeBox, "Graph range" },
        { &themeBox, "Theme" }, { &scaleBox, "Interface scale" },
        { &analyzerSource, "Spectrum source" }, { &analyzerBlock, "FFT size" },
        { &analyzerSmooth, "Spectrum smoothing" }, { &analyzerSpeed, "Spectrum speed" },
        { &analyzerHoldTime, "Peak hold time" }, { &analyzerPanel.closeBtn, "Close analyzer settings" },
        { &modeButtons[0], "Stereo curve" }, { &modeButtons[1], "Mid curve" },
        { &modeButtons[2], "Side curve" }, { &monoTag, "Mono input" }, { &panel.slopeBtn, "Filter slope" }
    };
    for (const auto& entry : names)
    {
        entry.first->setName (entry.second);
        entry.first->setTitle (entry.second);
        if (auto* slider = dynamic_cast<juce::Slider*> (entry.first))
            for (auto* child : slider->getChildren())
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    label->setTitle (entry.second);
    }
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
        bandOverview.buttons[size_t (i)].setTitle ("Band " + juce::String (i + 1));
    std::function<void (juce::Component&)> focusOutlines = [&] (juce::Component& c)
    {
        if (dynamic_cast<juce::Button*> (&c) != nullptr || dynamic_cast<juce::Slider*> (&c) != nullptr
            || dynamic_cast<juce::ComboBox*> (&c) != nullptr || c.getWantsKeyboardFocus())
            c.setHasFocusOutline (true);
        for (auto* child : c.getChildren()) focusOutlines (*child);
    };
    focusOutlines (*this);
    setWantsKeyboardFocus (true);
    startTimerHz (kTimerHz);
}

juce::Rectangle<int> RookEQEditor::logicalBounds() const noexcept
{
    const float scale = interfaceScale();
    return { 0, 0, juce::roundToInt (float (getWidth()) / scale),
                   juce::roundToInt (float (getHeight()) / scale) };
}

juce::Point<float> RookEQEditor::logicalPoint (juce::Point<float> point) const noexcept
{
    return point / interfaceScale();
}

void RookEQEditor::applyInterfaceScaleToChildren()
{
    const auto transform = juce::AffineTransform::scale (interfaceScale());
    for (auto* child : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*> (child) == nullptr)
            child->setTransform (transform);
}

void RookEQEditor::setInterfaceScalePercent (int requested)
{
    const int next = normaliseInterfaceScale (requested);
    if (next == interfaceScalePercent)
        return;

    const float oldScale = interfaceScale();
    const int logicalW = juce::jlimit (kMinW, kMaxW,
        juce::roundToInt (float (getWidth()) / oldScale));
    const int logicalH = juce::jlimit (kMinH, kMaxH,
        juce::roundToInt (float (getHeight()) / oldScale));

    interfaceScalePercent = next;
    processorRef.editorScalePercent = next;
    scaleBox.setSelectedId (next, juce::dontSendNotification);

    const float scale = interfaceScale();
    setResizeLimits (juce::roundToInt (float (kMinW) * scale),
                     juce::roundToInt (float (kMinH) * scale),
                     juce::roundToInt (float (kMaxW) * scale),
                     juce::roundToInt (float (kMaxH) * scale));
    applyInterfaceScaleToChildren();
    setSize (juce::roundToInt (float (logicalW) * scale),
             juce::roundToInt (float (logicalH) * scale));
    repaint();
}

void RookEQEditor::setEditorViewMode (int mode)
{
    mode = juce::jlimit (0, 2, mode);
    if (storeWindowState)
        processorRef.editorView = mode;
    for (int i = 0; i < 3; ++i)
        modeButtons[size_t (i)].setToggleState (i == mode, juce::dontSendNotification);
    panel.modeBox.setSelectedItemIndex (mode, juce::dontSendNotification);
    repaint();
    curveStaticLayer.repaint();
}

void RookEQEditor::GlyphButton::paintButton (juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    const auto* look = dynamic_cast<rookeq::RookEQLookAndFeel*> (&getLookAndFeel());
    if (look != nullptr && shortLabel.isNotEmpty())
    {
        const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
        const auto& th = look->palette();
        rookeq::gauge::well (g, bounds, th, getToggleState());
        if (isEnabled()) buttonFeedback (g, bounds, isMouseOverButton, isButtonDown);
        auto glyph = rookeq::shapeGlyph (shape);
        glyph.applyTransform (juce::AffineTransform::fromTargetPoints (
            0, 0, 7, 4, 24, 0, float (getWidth() - 7), 4, 0, 24, 7, 18));
        g.setColour ((getToggleState() ? activeText (th) : th.text).withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f));
        g.strokePath (glyph, juce::PathStrokeType (1.1f));
        g.setFont (rookeq::bodyFont (11.0f));
        g.drawText (shortLabel, 0, 18, getWidth(), 13, juce::Justification::centred);
        return;
    }
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId),
                                           isMouseOverButton, isButtonDown);

    auto content = getLocalBounds().toFloat();
    auto b = shortLabel.isEmpty()
        ? content.reduced (getWidth() * 0.16f, getHeight() * 0.18f)
        : content.withTrimmedBottom (15.0f).reduced (getWidth() * 0.24f, 5.0f);
    juce::Path p = rookeq::shapeGlyph (shape);
    p.applyTransform (juce::AffineTransform::fromTargetPoints (
        0.0f, 0.0f, b.getX(), b.getY(),
        24.0f, 0.0f, b.getRight(), b.getY(),
        0.0f, 24.0f, b.getX(), b.getBottom()));
    g.setColour (getToggleState() ? findColour (juce::TextButton::textColourOnId)
                                  : findColour (juce::TextButton::textColourOffId));
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (shortLabel.isNotEmpty())
    {
        g.setFont (rookeq::displayFont (9.5f));
        g.drawText (shortLabel, getLocalBounds().removeFromBottom (16), juce::Justification::centred);
    }
}

void RookEQEditor::PresetButton::paintButton (juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    const auto* look = dynamic_cast<rookeq::RookEQLookAndFeel*> (&getLookAndFeel());
    if (look != nullptr)
    {
        rookeq::gauge::well (g, getLocalBounds().toFloat(), look->palette());
        if (isEnabled()) buttonFeedback (g, getLocalBounds().toFloat(), isMouseOverButton, isButtonDown);
        g.setFont (rookeq::bodyFont (17.0f));
        g.setColour (juce::Colour (0xffc7cbcf));
        g.drawText ((name.isEmpty() ? juce::String ("Default") : name) + (modified ? " *" : ""),
                    getLocalBounds(), juce::Justification::centred);
        return;
    }
    if (consoleCentre)
    {
        auto base = findColour (juce::TextButton::buttonColourId);
        if (isButtonDown)           base = base.darker (0.25f);
        else if (isMouseOverButton) base = base.brighter (0.08f);
        g.setColour (base);
        g.fillRect (getLocalBounds());
        g.setColour (findColour (juce::TextButton::textColourOnId).withAlpha (0.3f));
        g.drawRect (getLocalBounds(), 1);
    }
    else
    {
        getLookAndFeel().drawButtonBackground (g, *this,
                                               findColour (juce::TextButton::buttonColourId),
                                               isMouseOverButton, isButtonDown);
    }

    const bool noPreset = name.isEmpty();
    g.setColour (findColour (juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (noPreset ? 0.55f : 1.0f));
    g.setFont (rookeq::bodyFont (12.0f));
    const auto label = (noPreset ? juce::String ("Default") : name) + (modified ? " *" : "");
    g.drawText (label, getLocalBounds().reduced (8, 0),
                consoleCentre ? juce::Justification::centred : juce::Justification::centredLeft, true);
}

void RookEQEditor::IconGlyphButton::paintButton (juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    const auto* look = dynamic_cast<rookeq::RookEQLookAndFeel*> (&getLookAndFeel());
    if (look != nullptr && bool (getProperties()["rk_bandPower"]))
    {
        rookeq::gauge::well (g, getLocalBounds().toFloat(), look->palette());
        if (isEnabled()) buttonFeedback (g, getLocalBounds().toFloat(), isMouseOverButton, isButtonDown);
        if (getToggleState())
        {
            g.setColour (look->palette().accent);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 3.0f, 0.9f);
        }
        g.setColour (getToggleState() ? activeText (look->palette()) : look->palette().textDim);
        g.setFont (rookeq::bodyFont (17.0f));
        g.drawText (! isEnabled() ? "--" : getToggleState() ? "ON" : "OFF", getLocalBounds(), juce::Justification::centred);
        return;
    }
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this,
                                           findColour (on ? juce::TextButton::buttonOnColourId
                                                          : juce::TextButton::buttonColourId),
                                           isMouseOverButton, isButtonDown);

    const bool isPower = icon == rookeq::Icon::power;
    auto b = getLocalBounds().toFloat().reduced (getWidth() * (isPower ? 0.14f : 0.22f),
                                                 getHeight() * (isPower ? 0.08f : 0.22f));
    if (isPower)
        b = b.withSizeKeepingCentre (juce::jmin (kTagPowerGlyphSide, b.getWidth(), b.getHeight()),
                                     juce::jmin (kTagPowerGlyphSide, b.getWidth(), b.getHeight()));
    juce::Path p = rookeq::iconGlyph (icon);
    const auto transform = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                .getTransformToFit (isPower ? juce::Rectangle<float> { 3.0f, 3.0f, 18.0f, 18.0f }
                                                            : juce::Rectangle<float> { 0.0f, 0.0f, 24.0f, 24.0f },
                                                    b);
    p.applyTransform (transform);
    g.setColour (findColour (on ? juce::TextButton::textColourOnId
                                : juce::TextButton::textColourOffId));
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void RookEQEditor::TagGlyphButton::paintButton (juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    const bool on = getToggleState();
    const auto background = dynamicsGlyph
        ? findColour (juce::TextButton::buttonColourId)
        : findColour (on ? juce::TextButton::buttonOnColourId
                         : juce::TextButton::buttonColourId);
    getLookAndFeel().drawButtonBackground (g, *this,
                                           background,
                                           isMouseOverButton && isEnabled(), isButtonDown);

    const float side = juce::jmin (kTagListenGlyphSide,
                                   float (juce::jmin (getWidth(), getHeight())) * 0.86f);
    const auto b = getLocalBounds().toFloat().withSizeKeepingCentre (side, side);
    const auto fit = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                         .getTransformToFit ({ 0.0f, 0.0f, 24.0f, 24.0f }, b);
    const auto colour = (dynamicsGlyph && on
                            ? findColour (juce::TextButton::buttonOnColourId)
                            : findColour (on ? juce::TextButton::textColourOnId
                                             : juce::TextButton::textColourOffId))
                            .withMultipliedAlpha (isEnabled() ? 1.0f : 0.35f);
    const juce::PathStrokeType stroke (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    if (dynamicsGlyph)
    {
        for (int layer = 0; layer < 3; ++layer)
        {
            juce::Path p = rookeq::dynamicsEchoLayer (layer);
            p.applyTransform (fit);
            g.setColour (colour.withMultipliedAlpha (rookeq::kDynamicsEchoAlpha[layer]));
            g.strokePath (p, stroke);
        }
        return;
    }

    juce::Path p = rookeq::iconGlyph (rookeq::Icon::listen);
    p.applyTransform (fit);
    g.setColour (colour);
    g.strokePath (p, stroke);
}

void RookEQEditor::IconButton::paintButton (juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    const auto* look = dynamic_cast<rookeq::RookEQLookAndFeel*> (&getLookAndFeel());
    if (look != nullptr)
    {
        const auto b = getLocalBounds().toFloat().reduced (0.5f);
        if (icon != rookeq::Icon::settings || text.isNotEmpty())
            rookeq::gauge::well (g, b, look->palette(), getToggleState() && text.length() > 1);
        if (getToggleState() && text.length() == 1)
            rookeq::gauge::well (g, b.reduced (5), look->palette(), true);
        if (feedbackAlpha > 0.0f)
        {
            juce::Graphics::ScopedSaveState feedbackState (g);
            g.beginTransparencyLayer (feedbackAlpha);
            rookeq::gauge::well (g, b.reduced (5), look->palette(), true);
            g.endTransparencyLayer();
        }
        if (isEnabled()) buttonFeedback (g, b, isMouseOverButton, isButtonDown);
        const auto colour = juce::Colour (0xffbfc4c9).interpolatedWith (
                                activeText (look->palette()), getToggleState() ? 1.0f : feedbackAlpha)
                                .withMultipliedAlpha (isEnabled() ? 1.0f : 0.22f);
        g.setColour (colour);
        if (text.isNotEmpty())
        {
            g.setFont (rookeq::bodyFont (text.length() > 1 ? labelHeight : 17.0f));
            g.drawText (text, getLocalBounds(), juce::Justification::centred);
        }
        else if (consoleEdge == ConsoleEdge::left || consoleEdge == ConsoleEdge::right)
        {
            const auto centre = b.getCentre();
            const float direction = consoleEdge == ConsoleEdge::left ? -1.0f : 1.0f;
            juce::Path chevron;
            chevron.startNewSubPath (centre.x - direction * 2.25f, centre.y - 4.5f);
            chevron.lineTo (centre.x + direction * 2.25f, centre.y);
            chevron.lineTo (centre.x - direction * 2.25f, centre.y + 4.5f);
            g.strokePath (chevron, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
        }
        else if (icon == rookeq::Icon::settings)
        {
            const auto centre = b.getCentre();
            const float step = juce::MathConstants<float>::twoPi / 8.0f;
            juce::Path gear;
            for (int tooth = 0; tooth < 8; ++tooth)
                for (int corner = 0; corner < 4; ++corner)
                {
                    const float offset[] = { -0.5f, -0.18f, 0.18f, 0.5f };
                    const float angle = (float (tooth) + offset[corner]) * step;
                    const float radius = corner == 0 || corner == 3 ? 4.5f : 6.8f;
                    const auto point = centre + juce::Point<float> (std::sin (angle), -std::cos (angle)) * radius;
                    if (tooth == 0 && corner == 0) gear.startNewSubPath (point);
                    else gear.lineTo (point);
                }
            gear.closeSubPath();
            gear.setUsingNonZeroWinding (false);
            gear.addEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (centre));
            g.setColour (colour.withMultipliedAlpha (0.9f));
            g.fillPath (gear);
        }
        else
        {
            auto glyph = rookeq::iconGlyph (icon);
            const float side = 14.0f;
            glyph.applyTransform (juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                      .getTransformToFit ({ 0, 0, 24, 24 }, b.withSizeKeepingCentre (side, side)));
            g.strokePath (glyph, juce::PathStrokeType (1.4f));
        }
        return;
    }
    const bool on = getToggleState();
    const bool enabled = isEnabled();
    auto bounds = getLocalBounds().toFloat();
    bounds = consoleEdge == ConsoleEdge::none ? bounds.reduced (2.5f)
                                              : bounds.reduced (0.0f, 2.5f);
    const auto rawBase = findColour (juce::TextButton::buttonColourId);
    const auto activeColour = findColour (juce::TextButton::buttonOnColourId);
    const auto textColour = findColour (juce::TextButton::textColourOffId);
    auto base = rawBase;
    if (isButtonDown && enabled)           base = base.darker (0.25f);
    else if (isMouseOverButton && enabled) base = base.brighter (0.08f);

    juce::Path background;
    if (consoleEdge == ConsoleEdge::none)
        background.addRoundedRectangle (bounds, rookeq::kChromeCornerRadius);
    else if (consoleEdge == ConsoleEdge::middle)
        background.addRectangle (bounds);
    else
        background.addRoundedRectangle (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(),
                                        rookeq::kChromeCornerRadius, rookeq::kChromeCornerRadius,
                                        consoleEdge == ConsoleEdge::left,
                                        consoleEdge == ConsoleEdge::right,
                                        consoleEdge == ConsoleEdge::left,
                                        consoleEdge == ConsoleEdge::right);

    g.setColour (base);
    g.fillPath (background);
    g.setColour (! enabled ? rawBase.interpolatedWith (textColour, 0.10f)
                           : (on ? activeColour
                                 : findColour (juce::TextButton::textColourOnId).withAlpha (0.3f)));
    g.strokePath (background, juce::PathStrokeType (1.0f));

    const auto fg = ! enabled ? rawBase.interpolatedWith (textColour, 0.18f)
                              : textColour.interpolatedWith (activeColour, on ? 1.0f : feedbackAlpha);
    g.setColour (fg);
    if (text.isNotEmpty())
    {
        g.setFont (rookeq::displayFont (float (juce::jmin (getWidth(), getHeight())) * 0.46f));
        g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    const float side = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.56f;
    auto b = bounds.withSizeKeepingCentre (side, side);
    juce::Path p = rookeq::iconGlyph (icon);
    p.applyTransform (juce::AffineTransform::fromTargetPoints (
        0.0f, 0.0f, b.getX(), b.getY(),
        24.0f, 0.0f, b.getRight(), b.getY(),
        0.0f, 24.0f, b.getX(), b.getBottom()));
    g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

RookEQEditor::ShapePicker::ShapePicker()
{
    for (int i = 0; i < 8; ++i)
    {
        auto& b = buttons[size_t (i)];
        const int shapeIdx = kShapePickerOrder[i];
        b.shape = rookeq::Shape (shapeIdx);
        b.setTitle (kShapeNames[shapeIdx]);
        b.setDescription ("Select the " + juce::String (kShapeNames[shapeIdx]) + " filter type");
        b.setTooltip (juce::String (kShapeNames[shapeIdx]) + ": " + kShapeHints[shapeIdx]);
        b.setClickingTogglesState (false);
        b.onClick = [this, shapeIdx] { if (onPick) onPick (shapeIdx); };
        addAndMakeVisible (b);
    }
    setInterceptsMouseClicks (true, true);
}

void RookEQEditor::ShapePicker::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (cardColour);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (highlightColour.withAlpha (0.8f));
    g.drawRoundedRectangle (bounds.reduced (0.75f), 6.0f, 1.5f);
}

void RookEQEditor::ShapePicker::resized()
{
    auto r = getLocalBounds().reduced (4);
    const int n = int (buttons.size());
    const int cell = r.getWidth() / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
        buttons[size_t (i)].setBounds (r.removeFromLeft (cell));
}

void RookEQEditor::openShapePicker (juce::Rectangle<int> triggerScreenBounds, int currentShapeIdx,
                                    juce::Colour bandColour, std::function<void (int)> onPick)
{
    constexpr int kBtnW = 30, kBtnH = 30, kPad = 4;
    const int w = kBtnW * 8 + kPad * 2;
    const int h = kBtnH + kPad * 2;

    const auto localTrigger = getLocalArea (nullptr, triggerScreenBounds);
    int x = localTrigger.getCentreX() - w / 2;
    int y = localTrigger.getY() - h - 6;
    x = juce::jlimit (curveArea.getX(), juce::jmax (curveArea.getX(), curveArea.getRight() - w), x);
    if (y < curveArea.getY())
        y = localTrigger.getBottom() + 6;
    y = juce::jlimit (curveArea.getY(), juce::jmax (curveArea.getY(), curveArea.getBottom() - h), y);

    if (slopePickerOpen)
        closeSlopePicker();

    shapePicker.cardColour = theme().cardBg;
    shapePicker.onPick = [this, onPick] (int idx)
    {
        if (onPick)
            onPick (idx);
        closeShapePicker();
    };
    syncShapePickerHighlight (currentShapeIdx, bandColour);
    shapePicker.setBounds (x, y, w, h);
    shapePicker.setVisible (true);
    shapePicker.toFront (false);
    shapePickerOpen = true;
}

void RookEQEditor::closeShapePicker()
{
    shapePicker.setVisible (false);
    shapePickerOpen = false;
}

void RookEQEditor::syncShapePickerHighlight (int currentShapeIdx, juce::Colour bandColour)
{
    const bool changed = shapePicker.currentIndex != currentShapeIdx
                      || shapePicker.highlightColour != bandColour;
    shapePicker.currentIndex    = currentShapeIdx;
    shapePicker.highlightColour = bandColour;
    for (int i = 0; i < 8; ++i)
    {
        auto& b = shapePicker.buttons[size_t (i)];
        const bool isCurrent = (kShapePickerOrder[i] == currentShapeIdx);
        b.setColour (juce::TextButton::buttonColourId, isCurrent ? bandColour : theme().wellBg);
        b.setColour (juce::TextButton::textColourOffId, isCurrent ? theme().onAccent : theme().text);
        b.setToggleState (isCurrent, juce::dontSendNotification);
    }
    if (changed)
        shapePicker.repaint();
}

void RookEQEditor::syncSlopePickerHighlight (int currentValueDbPerOct, juce::Colour bandColour)
{
    const bool changed = slopePicker.currentValue != currentValueDbPerOct
                      || slopePicker.highlightColour != bandColour;
    slopePicker.currentValue    = currentValueDbPerOct;
    slopePicker.highlightColour = bandColour;
    for (int i = 0; i < 16; ++i)
    {
        auto& b = slopePicker.buttons[size_t (i)];
        const bool isCurrent = ((i + 1) * 6 == currentValueDbPerOct);
        b.setColour (juce::TextButton::buttonColourId, isCurrent ? bandColour : theme().wellBg);
        b.setColour (juce::TextButton::textColourOffId, isCurrent ? theme().onAccent : theme().text);
        b.setToggleState (isCurrent, juce::dontSendNotification);
    }
    if (changed)
        slopePicker.repaint();
}

RookEQEditor::SlopePicker::SlopePicker()
{
    for (int i = 0; i < 16; ++i)
    {
        auto& b = buttons[size_t (i)];
        const int dbPerOct = (i + 1) * 6;
        b.setButtonText (juce::String (dbPerOct) + " dB/oct");
        b.setClickingTogglesState (false);
        b.onClick = [this, dbPerOct] { if (onPick) onPick (dbPerOct); };
        addAndMakeVisible (b);
    }
    setInterceptsMouseClicks (true, true);
}

void RookEQEditor::SlopePicker::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (cardColour);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (highlightColour.withAlpha (0.8f));
    g.drawRoundedRectangle (bounds.reduced (0.75f), 6.0f, 1.5f);
}

void RookEQEditor::SlopePicker::resized()
{
    auto r = getLocalBounds().reduced (4);
    const int n = int (buttons.size());
    const int cell = r.getHeight() / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
        buttons[size_t (i)].setBounds (r.removeFromTop (cell));
}

void RookEQEditor::openSlopePicker (juce::Rectangle<int> triggerScreenBounds, int currentValueDbPerOct,
                                    juce::Colour bandColour, std::function<void (int)> onPick)
{
    constexpr int kBtnW = 84, kBtnH = 20, kPad = 4;
    const int w = kBtnW + kPad * 2;
    const int h = kBtnH * 16 + kPad * 2;

    const auto localTrigger = getLocalArea (nullptr, triggerScreenBounds);
    int x = localTrigger.getCentreX() - w / 2;
    int y = localTrigger.getY() - h - 6;
    x = juce::jlimit (curveArea.getX(), juce::jmax (curveArea.getX(), curveArea.getRight() - w), x);
    if (y < curveArea.getY())
        y = localTrigger.getBottom() + 6;
    y = juce::jlimit (curveArea.getY(), juce::jmax (curveArea.getY(), curveArea.getBottom() - h), y);

    if (shapePickerOpen)
        closeShapePicker();

    slopePicker.cardColour = theme().cardBg;
    slopePicker.onPick = [this, onPick] (int dbPerOct)
    {
        if (onPick)
            onPick (dbPerOct);
        closeSlopePicker();
    };
    syncSlopePickerHighlight (currentValueDbPerOct, bandColour);
    slopePicker.setBounds (x, y, w, h);
    slopePicker.setVisible (true);
    slopePicker.toFront (false);
    slopePickerOpen = true;
}

void RookEQEditor::closeSlopePicker()
{
    slopePicker.setVisible (false);
    slopePickerOpen = false;
}

void RookEQEditor::applyTheme()
{
    const auto& th = theme();
    lookAndFeel.setTheme (th);
    updateLink.setColour (juce::HyperlinkButton::textColourId, th.text);
    for (auto* sl : { &panel.freq, &panel.gain, &panel.q })
        sl->setTextBoxStyle (juce::Slider::TextBoxBelow,
                             false, 72, 25);
    inLabel.setText ("IN", juce::dontSendNotification);
    outLabel.setText ("OUT", juce::dontSendNotification);
    for (auto* label : { &inLabel, &outLabel })
        label->setFont (rookeq::bodyFont (16.0f));

    for (auto* b : { &analyzerHold, &analyzerPanel.onToggle, &analyzerFreeze })
    {
        b->setColour (juce::ToggleButton::textColourId, th.text);
        b->setColour (juce::ToggleButton::tickColourId, th.accent);
        b->setColour (juce::ToggleButton::tickDisabledColourId, th.textDim);
    }
    for (juce::Button* b : std::initializer_list<juce::Button*> {
             &linearPhase,
             &bypass, &resetButton, &settingsButton,
             &modeButtons[0], &modeButtons[1], &modeButtons[2], &monoTag,
             &tag.dynExpandBtn, &tag.listenBtn, &tag.dynOnBtn,
             &tag.dynAuditionBtn, &tag.dynExternal,
             &comparisonAButton, &copyComparisonButton, &comparisonBButton,
             &previousPresetButton, &nextPresetButton })
    {
        b->setColour (juce::TextButton::buttonColourId, th.wellBg);
        b->setColour (juce::TextButton::buttonOnColourId, th.accent);
        b->setColour (juce::TextButton::textColourOffId, th.textDim);
        b->setColour (juce::TextButton::textColourOnId, th.onAccent);
    }
    for (juce::Button* b : std::initializer_list<juce::Button*> { &analyzerPanel.closeBtn,
                             &panel.shapeBtn, &panel.slopeBtn, &presetBtn,
                             &undoButton, &redoButton })
    {
        b->setColour (juce::TextButton::buttonColourId, th.wellBg);
        b->setColour (juce::TextButton::textColourOffId, th.text);
        b->setColour (juce::TextButton::textColourOnId, th.onAccent);
    }
    for (auto& button : panel.filterButtons)
    {
        button.setColour (juce::TextButton::buttonColourId, th.wellBg);
        button.setColour (juce::TextButton::buttonOnColourId, th.accent);
        button.setColour (juce::TextButton::textColourOffId, th.textDim);
        button.setColour (juce::TextButton::textColourOnId, th.onAccent);
    }
    panel.deleteBtn.setColour (juce::TextButton::buttonColourId, th.wellBg);
    panel.deleteBtn.setColour (juce::TextButton::buttonOnColourId, th.accent);
    panel.deleteBtn.setColour (juce::TextButton::textColourOffId, th.text);
    panel.deleteBtn.setColour (juce::TextButton::textColourOnId, th.onAccent);
    for (auto* c : { &themeBox, &scaleBox, &rangeBox, &saturationStyle, &panel.modeBox, &panel.slopeBox,
                     &analyzerSource, &analyzerBlock, &analyzerSmooth,
                     &analyzerSpeed, &analyzerHoldTime })
    {
        c->setColour (juce::ComboBox::backgroundColourId, th.wellBg);
        c->setColour (juce::ComboBox::textColourId, th.text);
        c->setColour (juce::ComboBox::outlineColourId, th.border);
        c->setColour (juce::ComboBox::arrowColourId, th.textDim);
        c->setColour (juce::ComboBox::buttonColourId, th.wellBg);
    }
    for (auto* l : { &inLabel, &outLabel, &panel.filterLab, &panel.freqLab, &panel.gainLab,
                     &panel.qLab, &panel.modeLab, &panel.slopeLab,
                     &tag.dynAttackLab, &tag.dynReleaseLab })
        l->setColour (juce::Label::textColourId, th.textDim);
    for (auto* l : { &tag.dynMaxValue, &tag.dynThresholdValue })
        l->setColour (juce::Label::textColourId, th.text);
    for (auto* l : { &analyzerPanel.sourceLab, &analyzerPanel.blockLab,
                     &analyzerPanel.smoothLab, &analyzerPanel.speedLab,
                     &analyzerPanel.title })
        l->setColour (juce::Label::textColourId, th.textDim);

    inGain.setColour (juce::Slider::trackColourId, th.wellBg);
    inGain.setColour (juce::Slider::thumbColourId, th.accent);
    outGain.setColour (juce::Slider::trackColourId, th.wellBg);
    outGain.setColour (juce::Slider::thumbColourId, th.accent);

    resized();
    repaint();
}

RookEQEditor::~RookEQEditor()
{
    tag.listenBtn.releaseKeyboardHold();
    tag.dynAuditionBtn.releaseKeyboardHold();
    endCurveDrag();
    if (creationUndoOpen)
    {
        processorRef.endUndoableEdit();
        creationUndoOpen = false;
    }
    endFieldGesture (tagDrag);
    endFieldGesture (panelDrag);
    endGlobalFieldGestures();

    processorRef.auditionBand.store (-1, std::memory_order_relaxed);
    listenReleased();

    ROOKEQ_LOG (processorRef.diagnostics(),
        "editor close: live " + juce::String (getWidth()) + "x" + juce::String (getHeight())
            + ", stored " + juce::String (processorRef.editorWidth.load())
            + "x" + juce::String (processorRef.editorHeight.load()), {});

    // Detach listeners and the look and feel before their owners are destroyed.
    tag.listenBtn.removeMouseListener (&listenHoldListener);
    tag.dynAuditionBtn.removeMouseListener (&auditionHoldListener);
    removeMouseListener (&hintListener);
    setLookAndFeel (nullptr);
}

bool RookEQEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::F6Key) && ! key.getModifiers().isAnyModifierKeyDown()
        && selectedBand >= 0)
    {
        hoverBand = selectedBand;
        timerCallback();
        if (tag.isVisible())
        {
            if (tag.dynExpandBtn.isEnabled()) tag.dynExpandBtn.grabKeyboardFocus();
            else if (tag.listenBtn.isEnabled()) tag.listenBtn.grabKeyboardFocus();
        }
        return true;
    }
    if (key.isKeyCode (juce::KeyPress::escapeKey))
    {
        const bool handled = shapePickerOpen || slopePickerOpen || analyzerPanelWanted
            || listenHeldBand >= 0 || processorRef.auditionBand.load() >= 0;
        closeShapePicker();
        closeSlopePicker();
        analyzerPanelWanted = false;
        tag.listenBtn.releaseKeyboardHold();
        tag.dynAuditionBtn.releaseKeyboardHold();
        listenReleased();
        auditionReleased();
        return handled;
    }
    const auto modifiers = key.getModifiers();
    if (! modifiers.isCommandDown() && ! modifiers.isCtrlDown())
        return false;

    const auto character = juce::CharacterFunctions::toLowerCase (key.getKeyCode());
    if (character == 'z')
        return key.getModifiers().isShiftDown() ? processorRef.redo() : processorRef.undo();
    if (character == 'y')
        return processorRef.redo();
    return false;
}

void RookEQEditor::hintMouseMoved (const juce::MouseEvent& e)
{
    juce::Component* c = e.eventComponent;
    juce::TooltipClient* found = nullptr;
    while (c != nullptr)
    {
        if (auto* ttc = dynamic_cast<juce::TooltipClient*> (c))
            if (ttc->getTooltip().isNotEmpty())
            {
                found = ttc;
                break;
            }
        if (c == this)
            break;
        c = c->getParentComponent();
    }

    if (found == nullptr)
    {
        hintTarget = nullptr;
        hintDwellTicks = 0;
        hint.setVisible (false);
        return;
    }

    if (c != hintTarget)
    {
        hintTarget = c;
        hintDwellTicks = 0;
        hint.setVisible (false);
        hintPendingText = found->getTooltip();
    }
    hintScreenPos = e.getScreenPosition();
}

void RookEQEditor::hintMouseExited (const juce::MouseEvent& e)
{
    if (e.eventComponent == hintTarget)
    {
        hintTarget = nullptr;
        hintDwellTicks = 0;
        hint.setVisible (false);
    }
}

void RookEQEditor::hintMouseDown (const juce::MouseEvent&)
{
    hintDwellTicks = 0;
    hint.setVisible (false);
}

void RookEQEditor::HintPopup::setText (const juce::String& t)
{
    juce::AttributedString as (t);
    as.setFont (rookeq::bodyFont (13.0f));
    as.setColour (juce::Colours::white.withAlpha (0.92f));
    layout.createLayout (as, float (kMaxWidth - 2 * kPad));
    setSize (int (std::ceil (double (layout.getWidth())))  + 2 * kPad,
             int (std::ceil (double (layout.getHeight()))) + 2 * kPad);
}

void RookEQEditor::HintPopup::paint (juce::Graphics& g)
{
    g.setColour (cardColour);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f, 1.0f);
    layout.draw (g, getLocalBounds().reduced (kPad).toFloat());
}

juce::File RookEQEditor::presetDirectory()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                   .getChildFile ("Red Rook").getChildFile (rookeq::Diagnostics::dataFolder()).getChildFile ("Presets");
    dir.createDirectory();
    return dir;
}

juce::PropertiesFile::Options RookEQEditor::recentPresetOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = JucePlugin_Name;
    options.filenameSuffix = ".settings";
    options.folderName = "Red Rook";
    options.osxLibrarySubFolder = "Application Support/Red Rook";
    options.millisecondsBeforeSaving = -1;
    return options;
}

juce::File RookEQEditor::themePreferenceSettingsFile()
{
    auto options = recentPresetOptions();
    options.filenameSuffix = ".theme";
    return options.getDefaultFile();
}

int RookEQEditor::readThemePreference (const juce::File& file)
{
    if (file == juce::File())
        return -1;
    juce::FileInputStream stream (file);
    char buffer[65];
    const int size = stream.read (buffer, sizeof (buffer));
    if (! stream.openedOk() || size <= 0 || size > 64)
        return -1;
    const auto name = juce::String::fromUTF8 (buffer, size).trim();
    const int id = rookeq::themeIdForName (name);
    return name == rookeq::themeName (id) ? id : -1;
}

bool RookEQEditor::writeThemePreference (const juce::File& file, int id)
{
    if (file == juce::File())
        return true;
    if (id < 0 || id >= rookeq::kNumThemes || ! file.getParentDirectory().createDirectory())
        return false;
    juce::TemporaryFile temporary (file);
    return temporary.getFile().replaceWithText (juce::String (rookeq::themeName (id)) + "\n")
        && temporary.overwriteTargetFileWithTemporary();
}

void RookEQEditor::chooseTheme (int choice)
{
    const int id = rookeq::clampThemeId (choice);
    if (! writeThemePreference (themePreferenceFile, id))
    {
        themeBox.setSelectedItemIndex (editorThemeId, juce::dontSendNotification);
        juce::NativeMessageBox::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, "Rook EQ",
            "Could not save your theme choice. Check that your user settings folder is writable and try again.", this);
        return;
    }
    preferredThemeId = themePreferenceFile == juce::File() ? -1 : id;
    if (storeWindowState)
        processorRef.themeId = id;
    editorThemeId = id;
    themeBox.setSelectedItemIndex (id, juce::dontSendNotification);
    applyTheme();
    repaint();
    curveStaticLayer.repaint();
    analyzerLayer.repaint();
}

void RookEQEditor::syncThemePreference()
{
    const int stored = readThemePreference (themePreferenceFile);
    if (stored >= 0)
        preferredThemeId = stored;
    const int id = preferredThemeId >= 0 ? preferredThemeId
                                       : rookeq::clampThemeId (processorRef.themeId.load());
    processorRef.themeId = id;
    if (id != editorThemeId)
    {
        editorThemeId = id;
        themeBox.setSelectedItemIndex (id, juce::dontSendNotification);
        applyTheme();
        repaint();
        curveStaticLayer.repaint();
        analyzerLayer.repaint();
    }
}

juce::RecentlyOpenedFilesList RookEQEditor::readRecentPresets (const juce::File& settingsFile)
{
    juce::RecentlyOpenedFilesList recent;
    recent.setMaxNumberOfItems (5);
    juce::PropertiesFile settings (settingsFile, recentPresetOptions());
    if (settings.isValidFile())
    {
        const auto serialized = settings.getValue ("recentPresets");
        recent.restoreFromString (serialized);
        recent.removeNonExistentFiles();
        if (recent.toString() != serialized)
        {
            settings.setValue ("recentPresets", recent.toString());
            settings.saveIfNeeded();
        }
    }
    return recent;
}

bool RookEQEditor::rememberRecentPreset (const juce::File& preset,
                                         const juce::File& settingsFile)
{
    auto recent = readRecentPresets (settingsFile);
    recent.addFile (preset);

    juce::PropertiesFile settings (settingsFile, recentPresetOptions());
    if (! settings.isValidFile())
        return false;
    settings.setValue ("recentPresets", recent.toString());
    return settings.saveIfNeeded();
}

void RookEQEditor::showPresetMenu()
{
    auto recent = readRecentPresets (recentPresetSettings);
    juce::PopupMenu menu;
    menu.setLookAndFeel (&lookAndFeel);
    juce::Component::SafePointer<RookEQEditor> safeThis (this);

    if (recent.getNumFiles() > 0)
    {
        menu.addSectionHeader ("Recent presets");
        for (int i = 0; i < recent.getNumFiles(); ++i)
        {
            const auto file = recent.getFile (i);
            menu.addItem (file.getFileNameWithoutExtension(), [safeThis, file]
            {
                if (safeThis != nullptr)
                    safeThis->loadPresetFile (file);
            });
        }
        menu.addSeparator();
    }

    menu.addItem ("Open...", [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->loadPreset();
    });
    menu.addSeparator();
    const auto destination = processorRef.presetFile();
    menu.addItem ("Save", destination != juce::File{}, false, [safeThis, destination]
    {
        if (safeThis != nullptr && safeThis->processorRef.presetFile() == destination)
            safeThis->writePresetFile (destination);
    });
    menu.addItem ("Save As...", [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->savePreset();
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBtn));
}

void RookEQEditor::browsePreset (int direction)
{
    auto recent = readRecentPresets (recentPresetSettings);
    if (recent.getNumFiles() == 0)
        return;

    int current = -1;
    const auto currentPresetFile = processorRef.presetFile();
    for (int i = 0; i < recent.getNumFiles(); ++i)
        if (recent.getFile (i) == currentPresetFile)
            current = i;

    const int next = current < 0 ? (direction > 0 ? 0 : recent.getNumFiles() - 1)
                                 : (current + direction + recent.getNumFiles()) % recent.getNumFiles();
    loadPresetFile (recent.getFile (next), false);
}

void RookEQEditor::reportProblem()
{
    if (problemDialog != nullptr && problemDialog->isCurrentlyModal()) return;
    problemDialog = std::make_unique<rookeq::ProblemReportDialog> (processorRef.problemReporter(), theme(), this);
    juce::Component::SafePointer<juce::AlertWindow> safe (problemDialog.get());
    problemDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int)
    {
        if (safe != nullptr) safe->setVisible (false);
    }));
}

void RookEQEditor::pollUpdates()
{
    if (updates == nullptr) return;
    updates->poll (juce::Time::currentTimeMillis());
    const auto version = updates->available();
    if (version.isNotEmpty())
        updateLink.setTooltip ("Rook EQ " + version + " is available. Close your DAW before installing.");
    updateLink.setVisible (version.isNotEmpty());
    if (! awaitingUpdate || updates->busy()) return;
    awaitingUpdate = false;
    const bool offerLink = updates->failed() || version.isNotEmpty();
    const juce::String message = updates->failed()
        ? juce::String ("Could not check for updates. Try again later or visit the release page.")
        : version.isEmpty() ? juce::String ("Rook EQ " JucePlugin_VersionString " is up to date.")
        : "Rook EQ " + version + " is available. You have " JucePlugin_VersionString ".\n\n"
          "Save your project and close your DAW before installing.";
    auto options = juce::MessageBoxOptions().withTitle ("Rook EQ updates")
        .withAssociatedComponent (this).withIconType (juce::MessageBoxIconType::NoIcon)
        .withMessage (message);
    if (offerLink) options = options.withButton ("View release");
    updateMessage = juce::AlertWindow::showScopedAsync (options.withButton (offerLink ? "Close" : "OK"),
        [safe = juce::Component::SafePointer<RookEQEditor> (this), offerLink] (int choice)
        {
            if (safe != nullptr && offerLink && choice == 1)
                rookeq::UpdateChecker::releasePage().launchInDefaultBrowser();
        });
}

void RookEQEditor::showSettingsMenu()
{
    juce::PopupMenu menu, themes, scales;
    menu.setLookAndFeel (&lookAndFeel);
    juce::Component::SafePointer<RookEQEditor> safeThis (this);

    for (int i = 0; i < rookeq::kNumThemes; ++i)
        themes.addItem (rookeq::themeName (i), true, i == editorThemeId, [safeThis, i]
        {
            if (safeThis != nullptr)
                safeThis->chooseTheme (i);
        });
    for (const int percent : kInterfaceScales)
        scales.addItem (juce::String (percent) + "%", true, percent == interfaceScalePercent,
                        [safeThis, percent]
        {
            if (safeThis != nullptr)
                safeThis->scaleBox.setSelectedId (percent, juce::sendNotificationSync);
        });

    menu.addSubMenu ("Theme", themes);
    menu.addSubMenu ("Interface Scale", scales);
    juce::PopupMenu ranges;
    for (int i = 0; i < kNumManualRanges; ++i)
        ranges.addItem (juce::String::fromUTF8 ("\xc2\xb1") + juce::String (kManualRangeLadder[i], 0) + " dB",
                        true, i == rangeBox.getSelectedItemIndex(), [safeThis, i]
        {
            if (safeThis != nullptr) safeThis->rangeBox.setSelectedItemIndex (i, juce::sendNotificationSync);
        });
    menu.addSubMenu ("Graph Range", ranges);
    menu.addItem ("Analyzer Preferences...", [safeThis]
    {
        if (safeThis != nullptr)
            safeThis->analyzerPanelWanted = true;
    });
    menu.addSeparator();
   #if ROOKEQ_ENABLE_LOGGING
    menu.addItem ("Report a problem...", [safeThis]
    {
        if (safeThis != nullptr) safeThis->reportProblem();
    });
    menu.addItem (diagnosticExportBusy ? "Exporting diagnostic report..." : "Export diagnostic report...",
                  ! diagnosticExportBusy, false, [safeThis]
    {
        if (safeThis != nullptr) safeThis->exportDiagnosticReport();
    });
   #endif
    if (updates != nullptr)
    {
        menu.addItem (updates->busy() ? "Checking for updates..." : "Check for updates",
                      ! updates->busy(), false, [safeThis]
        {
            if (safeThis == nullptr) return;
            safeThis->awaitingUpdate = true;
            safeThis->updates->checkNow();
        });
        const bool weekly = updates->weekly();
        menu.addItem ("Check for updates weekly", true, weekly, [safeThis, weekly]
        {
            if (safeThis == nullptr || safeThis->updates->setWeekly (! weekly)) return;
            safeThis->updateMessage = juce::AlertWindow::showScopedAsync (juce::MessageBoxOptions()
                .withTitle ("Rook EQ updates").withAssociatedComponent (safeThis.getComponent())
                .withMessage ("Could not save the weekly update setting. Please try again.")
                .withButton ("OK"), nullptr);
        });
        menu.addSeparator();
    }
    menu.addItem (JucePlugin_Name " v" JucePlugin_VersionString, false, false, [] {});
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&settingsButton));
}

void RookEQEditor::exportDiagnosticReport()
{
    if (diagnosticExportBusy || diagnosticChooser != nullptr) return;
    juce::Component::SafePointer<RookEQEditor> safeThis (this);
    safeThis->diagnosticMessage = juce::AlertWindow::showScopedAsync (juce::MessageBoxOptions()
        .withIconType (juce::MessageBoxIconType::NoIcon).withTitle ("Export diagnostic report")
        .withMessage ("Includes recent Rook EQ events from this computer, build and host information, "
                      "sample rate, buffer sizes and sampled plugin settings. Logs are limited to 7 days and 20 MB.\n\n"
                      "No audio, projects, preset names or personal paths. Nothing is uploaded automatically. "
                      "You can review the ZIP before sharing it.\n\nChoose a new ZIP filename to save an offline report.")
        .withButton ("Choose ZIP...").withButton ("Cancel").withAssociatedComponent (this),
        [safeThis] (int result)
        {
            if (safeThis == nullptr || result != 1) return;
            safeThis->diagnosticChooser = std::make_unique<juce::FileChooser> (
                "Export diagnostic report", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                    .getChildFile ("RookEQ-report-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".zip"), "*.zip");
            safeThis->diagnosticChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [safeThis] (const juce::FileChooser& chooser)
                {
                    if (safeThis == nullptr) return;
                    auto destination = chooser.getResult();
                    safeThis->diagnosticChooser.reset();
                    if (destination == juce::File()) return;
                    destination = destination.withFileExtension (".zip");
                    safeThis->diagnosticExportBusy = true;
                    const bool started = safeThis->processorRef.diagnostics().exportReport (destination,
                        [safeThis, destination] (juce::Result exported)
                        {
                            if (safeThis == nullptr) return;
                            safeThis->diagnosticExportBusy = false;
                            auto options = juce::MessageBoxOptions().withTitle ("Rook EQ diagnostic report")
                                .withAssociatedComponent (safeThis.getComponent());
                            if (exported.failed())
                            {
                                safeThis->diagnosticMessage = juce::AlertWindow::showScopedAsync (options.withIconType (juce::MessageBoxIconType::WarningIcon)
                                    .withMessage (exported.getErrorMessage()).withButton ("OK"), nullptr);
                                return;
                            }
                            safeThis->diagnosticMessage = juce::AlertWindow::showScopedAsync (options.withMessage ("Saved " + destination.getFileName()
                                + "\n\nReview the ZIP, then choose it on the Dropbox upload page. Opening the page does not upload the report.")
                                .withButton ("Open upload page").withButton ("Show ZIP").withButton ("Done"),
                                [safeThis, destination] (int action)
                                {
                                    if (safeThis == nullptr) return;
                                    if (action == 1 && (juce::String (ROOKEQ_UPLOAD_URL).isEmpty() || ! juce::URL (ROOKEQ_UPLOAD_URL).launchInDefaultBrowser()))
                                        safeThis->diagnosticMessage = juce::AlertWindow::showScopedAsync (juce::MessageBoxOptions().withTitle ("Rook EQ")
                                            .withMessage ("The browser could not open. Your ZIP is saved; use the upload link in the alpha instructions.")
                                            .withButton ("OK").withAssociatedComponent (safeThis.getComponent()), nullptr);
                                    if (action == 2) destination.revealToUser();
                                });
                        });
                    if (! started)
                    {
                        safeThis->diagnosticExportBusy = false;
                        safeThis->diagnosticMessage = juce::AlertWindow::showScopedAsync (juce::MessageBoxOptions().withTitle ("Rook EQ")
                            .withMessage ("Diagnostics are unavailable or another export is running. Please retry.")
                            .withButton ("OK").withAssociatedComponent (safeThis.getComponent()), nullptr);
                    }
                });
        });
}

void RookEQEditor::savePreset()
{
    presetChooser = std::make_unique<juce::FileChooser> (
        "Save preset", presetDirectory().getChildFile ("Untitled.rookeq"), "*.rookeq");
    presetChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                    | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File{})
                return;
            if (! f.hasFileExtension ("rookeq"))
                f = f.withFileExtension ("rookeq");

            writePresetFile (f);
        });
}

bool RookEQEditor::writePresetFile (const juce::File& f)
{
    if (f == juce::File{})
        return false;

    const auto previousReference = processorRef.presetReferenceSnapshot();
    processorRef.markPresetReference (f.getFileNameWithoutExtension(), f);
    refreshPresetName();

    juce::MemoryBlock state;
    processorRef.getStateInformation (state);
    if (! f.replaceWithData (state.getData(), state.getSize()))
    {
        processorRef.restorePresetReference (previousReference);
        refreshPresetName();
        ROOKEQ_LOG (processorRef.diagnostics(), "preset save FAILED", {});
        juce::NativeMessageBox::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, "Rook EQ",
            "Could not save preset:\n" + f.getFullPathName()
                + "\n\nNothing was written. Your settings are unchanged, but they are not saved.",
            this);
        return false;
    }

    rememberRecentPreset (f, recentPresetSettings);
    return true;
}

void RookEQEditor::loadPreset()
{
    presetChooser = std::make_unique<juce::FileChooser> (
        "Load preset", presetDirectory(), "*.rookeq");
    presetChooser->launchAsync (juce::FileBrowserComponent::openMode
                                    | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f != juce::File{})
                loadPresetFile (f);
        });
}

bool RookEQEditor::loadPresetFile (const juce::File& f, bool addToRecent)
{
    if (! f.existsAsFile())
        return false;

    const auto fail = [this, f]
    {
        ROOKEQ_LOG (processorRef.diagnostics(),
            "preset load FAILED", {});
        juce::NativeMessageBox::showMessageBoxAsync (
            juce::MessageBoxIconType::WarningIcon, "Rook EQ",
            "Could not load preset:\n" + f.getFullPathName()
                + "\n\nThe file is not a readable Rook EQ preset. "
                  "The current settings are unchanged.",
            this);
        return false;
    };

    const auto bytes = f.getSize();
    if (bytes <= 0 || bytes > 8 * 1024 * 1024)
        return fail();

    juce::MemoryBlock state;
    if (! f.loadFileAsData (state))
        return fail();

    // Sound presets must not resize the editor.
    const int w  = processorRef.editorWidth.load();
    const int h  = processorRef.editorHeight.load();
    const int v  = processorRef.editorView.load();
    const int rs = processorRef.editorRangeStep.load();
    const int savedScale = processorRef.editorScalePercent.load();
    const int savedTheme = processorRef.themeId.load();
    const int savedAnalyzerOn = processorRef.analyzerOn.load();
    const int savedAnalyzerBlock = processorRef.analyzerBlock.load();
    const int savedAnalyzerSmooth = processorRef.analyzerSmooth.load();
    const int savedAnalyzerSpeed = processorRef.analyzerSpeed.load();
    const int savedAnalyzerHold = processorRef.analyzerHold.load();
    const int savedAnalyzerHoldTime = processorRef.analyzerHoldTime.load();
    const int savedAnalyzerSource = processorRef.analyzerSource.load();

    const int before = processorRef.stateReloads.load();
    processorRef.beginUndoableEdit ("Load preset");
    processorRef.setStateInformation (state.getData(), int (state.getSize()));
    if (processorRef.stateReloads.load() == before)
    {
        processorRef.endUndoableEdit();
        return fail();
    }

    processorRef.editorWidth  = w;
    processorRef.editorHeight = h;
    processorRef.editorView   = v;
    processorRef.editorRangeStep = rs;
    processorRef.editorScalePercent = savedScale;
    processorRef.themeId = savedTheme;
    processorRef.analyzerOn = savedAnalyzerOn;
    processorRef.analyzerBlock = savedAnalyzerBlock;
    processorRef.analyzerSmooth = savedAnalyzerSmooth;
    processorRef.analyzerSpeed = savedAnalyzerSpeed;
    processorRef.analyzerHold = savedAnalyzerHold;
    processorRef.analyzerHoldTime = savedAnalyzerHoldTime;
    processorRef.analyzerSource = savedAnalyzerSource;

    processorRef.markPresetReference (f.getFileNameWithoutExtension(), f);
    refreshPresetName();
    processorRef.endUndoableEdit();
    if (addToRecent)
        rememberRecentPreset (f, recentPresetSettings);
    return true;
}

void RookEQEditor::refreshPresetName()
{
    const juce::String n = processorRef.presetName();
    const bool modified = processorRef.presetModified();
    if (n == presetBtn.name && modified == presetBtn.modified)
        return;
    presetBtn.name = n;
    presetBtn.modified = modified;
    presetBtn.repaint();
}

void RookEQEditor::resetAllParameters()
{
    processorRef.beginUndoableEdit ("Reset all parameters");
    for (auto* p : processorRef.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            rp->beginChangeGesture();
            rp->setValueNotifyingHost (rp->getDefaultValue());
            rp->endChangeGesture();
        }
    processorRef.endUndoableEdit();
    ROOKEQ_LOG (processorRef.diagnostics(), "reset-to-defaults", {});
}

rookeq::Band RookEQEditor::bandFromParams (int band) const
{
    auto& s = processorRef.state();
    const juce::String pre = "b" + juce::String (band + 1) + "_";
    rookeq::Band b;
    b.enabled       = s.getRawParameterValue (pre + "on")->load() > 0.5f;
    b.shape         = static_cast<rookeq::Shape> (
                          juce::jlimit (0, 7, int (s.getRawParameterValue (pre + "shape")->load())));
    b.frequencyHz   = double (s.getRawParameterValue (pre + "freq")->load());
    b.gainDb        = double (s.getRawParameterValue (pre + "gain")->load());
    b.q             = double (s.getRawParameterValue (pre + "q")->load());
    b.slopeDbPerOct = double (s.getRawParameterValue (pre + "slope")->load());
    b.placement     = static_cast<rookeq::Placement> (
                          juce::jlimit (0, 2, int (s.getRawParameterValue (pre + "place")->load())));
    b.dynOn          = s.getRawParameterValue (pre + "dynon")->load() > 0.5f;
    b.dynThresholdDb = double (s.getRawParameterValue (pre + "dynthresh")->load());
    b.dynAttackMs    = double (s.getRawParameterValue (pre + "dynattack")->load());
    b.dynReleaseMs   = double (s.getRawParameterValue (pre + "dynrelease")->load());
    b.dynKneeDb      = double (s.getRawParameterValue (pre + "dynknee")->load());
    b.dynExternalSidechain = s.getRawParameterValue (pre + "dynext")->load() > 0.5f;
    return b;
}

bool RookEQEditor::rebuildDisplayDesigns()
{
    displaySampleRate = processorRef.getSampleRate() > 0.0 ? processorRef.getSampleRate() : 48000.0;

    Fnv1aFold fold;
    auto foldBool = [&fold] (bool b) { fold.bits (b ? 1u : 0u); };

    fold.real (displaySampleRate);
    fold.bits (std::uint64_t (selectedBand + 1));

    std::array<rookeq::Band, RookEQProcessor::numBands> bands;
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        bands[size_t (i)] = bandFromParams (i);
        const auto& b = bands[size_t (i)];
        foldBool (b.enabled);
        fold.bits (std::uint64_t (int (b.shape)));
        fold.real (b.frequencyHz);
        fold.real (b.gainDb);
        fold.real (b.q);
        fold.real (b.slopeDbPerOct);
        fold.bits (std::uint64_t (int (b.placement)));
        foldBool (b.dynOn);
        fold.real (b.dynThresholdDb);
        fold.real (b.dynAttackMs);
        fold.real (b.dynReleaseMs);
        fold.real (b.dynKneeDb);
        foldBool (b.dynExternalSidechain);
    }

    if (lastDisplayFingerprintValid && fold.fp == lastDisplayFingerprint && ! anyLiveDynamicsActive)
        return false;
    lastDisplayFingerprint = fold.fp;
    lastDisplayFingerprintValid = true;

    anyLiveDynamicsActive = false;

    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        const rookeq::Band& b = bands[size_t (i)];
        displayDesigns[size_t (i)].build (b, displaySampleRate);

        if (b.enabled && b.dynOn && rookeq::shapeUsesGain (b.shape))
        {
            rookeq::Band withOffset = b;
            withOffset.gainDb = double (processorRef.liveDynamicOffsetDb (i));
            liveDisplayDesigns[size_t (i)].build (withOffset, displaySampleRate);
            anyLiveDynamicsActive = true;
        }
        else
        {
            liveDisplayDesigns[size_t (i)].build (b, displaySampleRate);
        }
    }

    offPreviewBand = -1;
    if (selectedBand >= 0 && ! bandIsOn (selectedBand)
        && bandHasSavedSettings (bands[size_t (selectedBand)], selectedBand))
    {
        rookeq::Band forced = bands[size_t (selectedBand)];
        forced.enabled = true;
        offPreviewDesign.build (forced, displaySampleRate);
        offPreviewBand = selectedBand;
    }
    return true;
}

const std::vector<double>& RookEQEditor::pixelFreqs (juce::Rectangle<int> a) const
{
    if (a.getWidth() != pixelFreqW || a.getX() != pixelFreqX0)
    {
        pixelFreqW = a.getWidth();
        pixelFreqX0 = a.getX();
        pixelFreqCache.resize (size_t (juce::jmax (0, pixelFreqW)) + 1);
        for (size_t i = 0; i < pixelFreqCache.size(); ++i)
            pixelFreqCache[i] = xToF (double (pixelFreqX0 + int (i)), a, xWarp());
    }
    return pixelFreqCache;
}

double RookEQEditor::displayMagnitudeDb (double f, int placementGroup) const
{
    const rookeq::ResponseTrig t (2.0 * juce::MathConstants<double>::pi * f / displaySampleRate);
    double mag = 1.0;
    for (const auto& d : displayDesigns)
        if (int (d.placement) == placementGroup)
            mag *= rookeq::magnitudeSquared (d, t);
    return rookeq::magnitudeToDb (mag);
}

double RookEQEditor::liveDisplayMagnitudeDb (double f, int placementGroup) const
{
    const rookeq::ResponseTrig t (2.0 * juce::MathConstants<double>::pi * f / displaySampleRate);
    double mag = 1.0;
    for (const auto& d : liveDisplayDesigns)
        if (int (d.placement) == placementGroup)
            mag *= rookeq::magnitudeSquared (d, t);
    return rookeq::magnitudeToDb (mag);
}

double RookEQEditor::bandMagnitudeDb (double f, int band) const
{
    const rookeq::ResponseTrig t (2.0 * juce::MathConstants<double>::pi * f / displaySampleRate);
    const auto& d = (band == offPreviewBand) ? offPreviewDesign : displayDesigns[size_t (band)];
    return rookeq::magnitudeToDb (rookeq::magnitudeSquared (d, t));
}

void RookEQEditor::parentHierarchyChanged()
{
   #if JUCE_WINDOWS
    if (auto* peer = getPeer())
    {
        const int software = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");
        if (software >= 0 && peer->getCurrentRenderingEngine() != software)
        {
            peer->setCurrentRenderingEngine (software);
            ROOKEQ_LOG (processorRef.diagnostics(), "renderer selected: Software Renderer", {});
        }
    }
   #endif
}

void RookEQEditor::timerCallback()
{
    if (++themePreferenceTicks >= ticksFor (1.0))
    {
        themePreferenceTicks = 0;
        syncThemePreference();
        if (isShowing() && ! processorRef.isNonRealtime()) pollUpdates();
    }
    processorRef.updatePresetModifiedState();
    refreshPresetName();
    // Hosts can change the channel layout while the editor is open.
    const int chans = processorRef.getMainBusNumInputChannels();
    if (chans != lastInputChannels)
    {
        lastInputChannels = chans;
        if (chans < 2 && processorRef.editorView.load() != 0)
            setEditorViewMode (0);
        resized();
    }

    if (settleTicks > 0 && --settleTicks == 0 && wantW > 0)
    {
        if (getWidth() != wantW || getHeight() != wantH)
        {
            ROOKEQ_LOG (processorRef.diagnostics(),
                "editor size re-applied: host settled at " + juce::String (getWidth())
                    + "x" + juce::String (getHeight()) + ", asking again for "
                    + juce::String (wantW) + "x" + juce::String (wantH), {});
            setSize (wantW, wantH);
        }
    }

   #if ROOKEQ_ENABLE_LOGGING
    if (! loggedLayout && settleTicks == 0 && ! curveArea.isEmpty())
    {
        loggedLayout = true;
        ROOKEQ_LOG (processorRef.diagnostics(),
            "layout: curve " + juce::String (curveArea.getWidth()) + "x"
                + juce::String (curveArea.getHeight())
                + ", rails 2x" + juce::String (kRailGroupW)
                + ", window " + juce::String (getWidth()) + "x" + juce::String (getHeight())
                + " (in meter " + inMeterArea.toString()
                + ", out meter " + outMeterArea.toString() + ")"
                + ", tag " + juce::String (BandTag::kW) + "x"
                + juce::String (tag.wantedHeight())
                + ", dash " + juce::String (dashArea.getWidth()) + "x"
                + juce::String (dashArea.getHeight())
                + " (" + juce::String (100.0 * double (dashArea.getHeight())
                                       / juce::jmax (1.0, double (curveArea.getHeight())), 1)
                + "% of curve height)", {});
    }
   #endif

    if (hintTarget != nullptr && ! hint.isVisible()
        && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        if (++hintDwellTicks >= ticksFor (0.5))
        {
            hint.cardColour = theme().cardBg;
            hint.setText (hintPendingText);
            const auto local = logicalPoint (getLocalPoint (nullptr, hintScreenPos).toFloat()).toInt();
            const auto bounds = logicalBounds();
            const int x = juce::jlimit (0, juce::jmax (0, bounds.getWidth() - hint.getWidth()), local.x + 16);
            const int y = juce::jlimit (0, juce::jmax (0, bounds.getHeight() - hint.getHeight()), local.y + 20);
            hint.setTopLeftPosition (x, y);
            hint.setVisible (true);
            hint.toFront (false);
        }
    }

    if (processorRef.stateReloads.load() != seenStateReloads)
    {
        setInterfaceScalePercent (processorRef.editorScalePercent.load());
        syncAnalyzerControls();
        setEditorViewMode (juce::jlimit (0, 2, processorRef.editorView.load()));
        rangeBox.setSelectedItemIndex (
            juce::jlimit (0, kNumManualRanges - 1, processorRef.editorRangeStep.load()),
            juce::dontSendNotification);
        // Project recall must not replace an explicit user theme choice.
        refreshPresetName();
        syncThemePreference();
    }

    const bool displayDesignsRebuilt = rebuildDisplayDesigns();

   #if ROOKEQ_ENABLE_LOGGING
    auto& s = processorRef.state();
    Fnv1aFold dumpFold;
    struct BandSnapshot
    {
        bool on = false;
        float shape = 0, freq = 0, gain = 0, q = 0, slope = 0;
    };
    std::array<BandSnapshot, RookEQProcessor::numBands> bandSnapshot;
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        const juce::String pre = "b" + juce::String (i + 1) + "_";
        auto& snap = bandSnapshot[size_t (i)];
        snap.on = s.getRawParameterValue (pre + "on")->load() > 0.5f;
        dumpFold.bits (snap.on ? 1u : 0u);
        if (! snap.on)
            continue;
        snap.shape = s.getRawParameterValue (pre + "shape")->load();
        snap.freq = s.getRawParameterValue (pre + "freq")->load();
        snap.gain = s.getRawParameterValue (pre + "gain")->load();
        snap.q = s.getRawParameterValue (pre + "q")->load();
        snap.slope = s.getRawParameterValue (pre + "slope")->load();
        dumpFold.real (double (snap.shape));
        dumpFold.real (double (snap.freq));
        dumpFold.real (double (snap.gain));
        dumpFold.real (double (snap.q));
        dumpFold.real (double (snap.slope));
    }
   #endif

    updateDisplayRange();
    updateHandlePositions();
    refreshBandOverview();
    advanceHandleFades();
    chromeBand = chromeWantBand();
    if (selectedBand >= 0
        && (! handles[size_t (selectedBand)].live || ! handles[size_t (selectedBand)].inView))
        selectedBand = -1;
    {
        const int ab = processorRef.auditionBand.load (std::memory_order_relaxed);
        const bool on = ab >= 0 && bandIsOn (ab);
        if (ab >= 0 && ab == auditionOnBand && ! on)
            processorRef.auditionBand.store (-1, std::memory_order_relaxed);
        auditionOnBand = on ? ab : -1;
    }
    refreshTag();
    refreshPanel();
    refreshAnalyzerPanel();
    updateGhost();

    if (listenHeldBand >= 0)
        listenShownBand = listenHeldBand;
    listenAlpha = fadeTick (listenAlpha, listenHeldBand >= 0 ? 1.0 : 0.0);

    {
        Fnv1aFold fold;

        fold.real (displayRangeDb);
        fold.bits (std::uint64_t (selectedBand + 1));
        fold.real (listenAlpha);
        fold.bits (std::uint64_t (listenShownBand + 1));
        for (const auto& h : handles)
        {
            fold.real (double (h.pos.x));
            fold.real (double (h.pos.y));
            fold.real (h.alpha);
            fold.real (h.modelNodeDb);
        }
        fold.real (double (ghost.pos.x));
        fold.real (double (ghost.pos.y));
        fold.real (ghost.alpha);
        fold.bits (std::uint64_t (ghost.slot + 1));
        fold.real (ghost.band.frequencyHz);
        fold.real (ghost.band.gainDb);

        const bool mustRedraw = ! lastCurveVisualFingerprintValid
                                 || anyLiveDynamicsActive
                                 || displayDesignsRebuilt;
        if (mustRedraw || fold.fp != lastCurveVisualFingerprint)
            curveStaticLayer.repaint();

        lastCurveVisualFingerprint = fold.fp;
        lastCurveVisualFingerprintValid = true;
    }

    if (updateMeter (inMeter, processorRef.inputLevels()))
        repaint (meterRepaintBounds (inMeterArea));
    if (updateMeter (outMeter, processorRef.outputLevels()))
        repaint (meterRepaintBounds (outMeterArea));
    const bool canUndo = processorRef.canUndo();
    const bool canRedo = processorRef.canRedo();
    undoButton.setEnabled (canUndo);
    redoButton.setEnabled (canRedo);
    undoButton.setAlpha (canUndo ? 1.0f : 0.30f);
    redoButton.setAlpha (canRedo ? 1.0f : 0.30f);
    const bool comparisonA = processorRef.comparisonSlot()
                             == RookEQProcessor::ComparisonSlot::a;
    comparisonAButton.setToggleState (comparisonA, juce::dontSendNotification);
    comparisonBButton.setToggleState (! comparisonA, juce::dontSendNotification);
    if (copyFeedbackTicks > 0)
    {
        copyComparisonButton.feedbackAlpha = float (--copyFeedbackTicks) / float (kCopyFeedbackTicks);
        comparisonBButton.feedbackAlpha = copyComparisonButton.feedbackAlpha;
        copyComparisonButton.repaint();
        comparisonBButton.repaint();
    }
    updateAnalyzer();

    if (analyzerPanel.onToggle.getToggleState())
        analyzerLayer.repaint();

   #if ROOKEQ_ENABLE_LOGGING
    ++ticksSinceLog;
    const bool changed = ! lastWrittenParamFingerprintValid
                          || dumpFold.fp != lastWrittenParamFingerprint;
    if (changed && ticksSinceLog >= ticksFor (0.2))
    {
        ticksSinceLog = 0;
        lastWrittenParamFingerprint = dumpFold.fp;
        lastWrittenParamFingerprintValid = true;

        juce::String dump;
        for (int i = 0; i < RookEQProcessor::numBands; ++i)
        {
            const auto& snap = bandSnapshot[size_t (i)];
            if (! snap.on)
                continue;
            dump << "[" << (i + 1) << " sh=" << int (snap.shape)
                 << " f=" << juce::String (snap.freq, 1)
                 << " g=" << juce::String (snap.gain, 2)
                 << " q=" << juce::String (snap.q, 3)
                 << " sl=" << juce::String (snap.slope, 0) << "] ";
        }

        double lo = 0.0, hi = 0.0;
        const double fEnd = juce::jmin (kMaxF, 0.5 * displaySampleRate);
        const int activeGroup = processorRef.editorView.load();
        for (int i = 0; i < 240; ++i)
        {
            const double f = kMinF * std::pow (fEnd / kMinF, double (i) / 239.0);
            const double db = displayMagnitudeDb (f, activeGroup);
            if (! std::isfinite (db)) { lo = hi = std::nan (""); break; }
            lo = juce::jmin (lo, db);
            hi = juce::jmax (hi, db);
        }

        ROOKEQ_LOG (processorRef.diagnostics(),
            juce::String ("param-change curveDb=") + juce::String (lo, 2)
                + ".." + juce::String (hi, 2),
            dump);
    }
   #endif
}

void RookEQEditor::syncAnalyzerControls()
{
    seenStateReloads = processorRef.stateReloads.load();

    bool changed = false;
    auto setToggle = [&changed] (juce::Button& b, bool on)
    {
        changed = changed || b.getToggleState() != on;
        b.setToggleState (on, juce::dontSendNotification);
    };
    auto setIndex = [&changed] (juce::ComboBox& c, int idx)
    {
        changed = changed || c.getSelectedItemIndex() != idx;
        c.setSelectedItemIndex (idx, juce::dontSendNotification);
    };

    setToggle (analyzerPanel.onToggle, processorRef.analyzerOn.load() != 0);
    setToggle (analyzerHold,           processorRef.analyzerHold.load() != 0);
    setToggle (analyzerFreeze, false);
    setIndex (analyzerSource,
              juce::jlimit (0, int (RookEQProcessor::AnalyzerSource::count) - 1,
                            processorRef.analyzerSource.load()));
    setIndex (analyzerHoldTime,
              juce::jlimit (0, rookeq::spectrum::kNumHoldTimes - 1, processorRef.analyzerHoldTime.load()));
    setIndex (analyzerBlock,
              juce::jlimit (0, rookeq::spectrum::kNumSizes - 1, processorRef.analyzerBlock.load()));
    setIndex (analyzerSmooth, juce::jlimit (0, 3, processorRef.analyzerSmooth.load()));
    setIndex (analyzerSpeed,  juce::jlimit (0, 2, processorRef.analyzerSpeed.load()));

    if (changed)
    {
        resetAnalyzer();
        repaint();
        if (storeWindowState)
            ROOKEQ_LOG (processorRef.diagnostics(), "state reload: analyzer settings re-synced", {});
    }
}

void RookEQEditor::resetAnalyzer()
{
    for (auto& v : analyzerTraceDb)      v = rookeq::spectrum::kSilentDb;
    for (auto& v : analyzerHoldDb)       v = rookeq::spectrum::kSilentDb;
    for (auto& v : analyzerHoldDisplayDb) v = rookeq::spectrum::kSilentDb;
    for (auto& v : analyzerHoldDwell)    v = 0;
    analyzerHasFrame = false;
    analyzerHasAvg = false;
    analyzerCompareHasAvg = false;
    analyzerCompareHasFrame = false;
}

void RookEQEditor::updateAnalyzer()
{
    const int columns = curveArea.getWidth();
    if (columns <= 0)
        return;

    if (columns != analyzerColumns)
    {
        analyzerFreeze.setToggleState (false, juce::dontSendNotification);
        ROOKEQ_LOG (processorRef.diagnostics(),
            juce::String ("analyzer resize ") + juce::String (analyzerColumns)
                + " -> " + juce::String (columns) + " columns -> hold and trace reset",
            {});
        analyzerColumns = columns;
        analyzerRawDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerSmoothDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerTraceDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerHoldDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerHoldMaxDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerHoldDisplayDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerHoldDwell.assign (size_t (columns), 0);
        analyzerTraceTailDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerHoldTailDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerCompareRawDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerCompareSmoothDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerCompareTraceDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerCompareTraceTailDb.assign (size_t (columns), rookeq::spectrum::kSilentDb);
        analyzerHasFrame = false;
        analyzerCompareHasFrame = false;
    }

    if (! analyzerPanel.onToggle.getToggleState())
        return;
    if (analyzerFreeze.getToggleState())
        return;

    const auto source = static_cast<RookEQProcessor::AnalyzerSource> (
        juce::jlimit (0, int (RookEQProcessor::AnalyzerSource::count) - 1,
                      analyzerSource.getSelectedItemIndex()));
    rookeq::SpectrumTap* primaryTap = &processorRef.postAnalyzerTap();
    rookeq::SpectrumTap* compareTap = nullptr;
    if (source == RookEQProcessor::AnalyzerSource::pre)
        primaryTap = &processorRef.preAnalyzerTap();
    else if (source == RookEQProcessor::AnalyzerSource::prePost)
        compareTap = &processorRef.preAnalyzerTap();
    else if (source == RookEQProcessor::AnalyzerSource::sidechain)
    {
        if (! processorRef.sidechainAnalyzerAvailable())
        {
            resetAnalyzer();
            return;
        }
        primaryTap = &processorRef.sidechainAnalyzerTap();
    }

    const int blockIdx  = analyzerBlock.getSelectedItemIndex();
    const int smoothSel = analyzerSmooth.getSelectedItemIndex();
    const bool blockChanged = (blockIdx != analyzerHeldBlock);

    if (blockChanged || displaySampleRate != analyzerHeldRate)
    {
        analyzerHeldRate = displaySampleRate;
        analyzerHasAvg   = false;
        analyzerCompareHasAvg = false;
    }

    if (blockChanged || smoothSel != analyzerHeldSmooth)
    {
        analyzerHeldBlock  = blockIdx;
        analyzerHeldSmooth = smoothSel;
        for (auto& h : analyzerHoldDb)    h = rookeq::spectrum::kSilentDb;
        for (auto& d : analyzerHoldDwell) d = 0;

        analyzerHasFrame = false;
        analyzerCompareHasFrame = false;

        ROOKEQ_LOG (processorRef.diagnostics(),
            juce::String ("analyzer block=")
                + juce::String (rookeq::spectrum::sizeForIndex (blockIdx))
                + " smooth=" + juce::String (smoothSel)
                + " -> trace snapped, hold cleared",
            {});
    }

    const int size = rookeq::spectrum::sizeForIndex (blockIdx);

    const int    hostBlockSamples     = std::max (1, processorRef.getBlockSize());
    const double hostCallbackSeconds  = double (hostBlockSamples) / std::max (1.0, displaySampleRate);
    const int    stallGraceTicks      = std::max (6, int (hostCallbackSeconds * double (kTimerHz) * 4.0) + 1);

    const std::uint64_t writePos = primaryTap->writePosition();
    if (writePos == analyzerLastWritePos)
        ++analyzerStallTicks;
    else
        analyzerStallTicks = 0;
    analyzerLastWritePos = writePos;

    const bool stalled = analyzerHasFrame && primaryTap->hasData()
                              && analyzerStallTicks >= stallGraceTicks;

    if (stalled != analyzerWasStalled)
    {
        ROOKEQ_LOG (processorRef.diagnostics(),
            juce::String (stalled ? "analyzer stall began" : "analyzer stall ended")
                + " (hostBlock=" + juce::String (hostBlockSamples)
                + " graceTicks=" + juce::String (stallGraceTicks)
                + " stallTicks=" + juce::String (analyzerStallTicks)
                + " hasFrame=" + juce::String (int (analyzerHasFrame))
                + " columns=" + juce::String (columns) + ")",
            {});
        analyzerWasStalled = stalled;
    }

    if (stalled)
    {
        std::fill (analyzerBlockBuf.begin(), analyzerBlockBuf.begin() + size, 0.0f);
        std::fill (analyzerBlockBufRight.begin(), analyzerBlockBufRight.begin() + size, 0.0f);
        std::fill (analyzerCompareBlockBuf.begin(), analyzerCompareBlockBuf.begin() + size, 0.0f);
        std::fill (analyzerCompareBlockBufRight.begin(), analyzerCompareBlockBufRight.begin() + size, 0.0f);
    }
    else if (! primaryTap->readLatest (analyzerBlockBuf.data(),
                                       analyzerBlockBufRight.data(), size))
    {
        return;
    }

    if (compareTap != nullptr
        && ! compareTap->readLatest (analyzerCompareBlockBuf.data(),
                                     analyzerCompareBlockBufRight.data(), size))
        return;

    const int bins = size / 2 + 1;
    if (stalled)
    {
        // Skip the FFT on silence but keep averaging, hold and release active.
        std::fill_n (analyzerPower.data(), bins, 0.0);
    }
    else
    {
        rookeq::spectrum::powerSpectrum (analyzerBlockBuf.data(), size,
                                         analyzerRe.data(), analyzerIm.data(),
                                         analyzerPower.data());
        rookeq::spectrum::powerSpectrum (analyzerBlockBufRight.data(), size,
                                         analyzerRe.data(), analyzerIm.data(),
                                         analyzerPowerRight.data());
        rookeq::spectrum::meanChannelPower (analyzerPower.data(), analyzerPowerRight.data(),
                                            bins, analyzerPower.data());
    }

    rookeq::spectrum::averagePower (
        analyzerAvgPower.data(), analyzerPower.data(), bins,
        rookeq::spectrum::averagingAlpha (
            rookeq::spectrum::averagingSeconds (analyzerSpeed.getSelectedItemIndex()),
            double (kTimerHz)),
        analyzerHasAvg);
    analyzerHasAvg = true;

    rookeq::spectrum::binLevelsDb (analyzerAvgPower.data(), bins, size, analyzerBinDb.data());
    // Use the same sample rate for the spectrum axis and Nyquist shading.
    rookeq::spectrum::columnLevelsDb (analyzerBinDb.data(), bins, size, displaySampleRate,
                                      columns, xWarp(), analyzerRawDb.data());

    static const double kSmoothOctaves[] = { 0.0, 1.0 / 12.0, 1.0 / 6.0, 1.0 / 3.0 };
    const int smoothIdx = juce::jlimit (0, 3, smoothSel);
    rookeq::spectrum::smoothDb (
        analyzerRawDb.data(), columns,
        rookeq::spectrum::smoothingHalfColumns (kSmoothOctaves[smoothIdx], columns),
        analyzerSmoothDb.data());

    if (compareTap != nullptr)
    {
        rookeq::spectrum::powerSpectrum (analyzerCompareBlockBuf.data(), size,
                                         analyzerRe.data(), analyzerIm.data(),
                                         analyzerComparePower.data());
        rookeq::spectrum::powerSpectrum (analyzerCompareBlockBufRight.data(), size,
                                         analyzerRe.data(), analyzerIm.data(),
                                         analyzerComparePowerRight.data());
        rookeq::spectrum::meanChannelPower (analyzerComparePower.data(),
                                            analyzerComparePowerRight.data(), bins,
                                            analyzerComparePower.data());
        rookeq::spectrum::averagePower (
            analyzerCompareAvgPower.data(), analyzerComparePower.data(), bins,
            rookeq::spectrum::averagingAlpha (
                rookeq::spectrum::averagingSeconds (analyzerSpeed.getSelectedItemIndex()),
                double (kTimerHz)),
            analyzerCompareHasAvg);
        analyzerCompareHasAvg = true;
        rookeq::spectrum::binLevelsDb (analyzerCompareAvgPower.data(), bins, size,
                                       analyzerCompareBinDb.data());
        rookeq::spectrum::columnLevelsDb (analyzerCompareBinDb.data(), bins, size,
                                          displaySampleRate, columns, xWarp(),
                                          analyzerCompareRawDb.data());
        rookeq::spectrum::smoothDb (
            analyzerCompareRawDb.data(), columns,
            rookeq::spectrum::smoothingHalfColumns (kSmoothOctaves[smoothIdx], columns),
            analyzerCompareSmoothDb.data());
    }
    else
    {
        analyzerCompareHasAvg = false;
        analyzerCompareHasFrame = false;
    }

    const double trackingDbPerSecond = rookeq::spectrum::speedDbPerSecond (
                                            analyzerSpeed.getSelectedItemIndex());
    const int holdIdx = analyzerHoldTime.getSelectedItemIndex();
    const bool holdForever = rookeq::spectrum::holdIsInfinite (holdIdx);
    const int holdDwellFrames = holdForever
        ? -1 : ticksFor (rookeq::spectrum::holdTimeForIndex (holdIdx));

    const double holdFallPerFrame = rookeq::spectrum::kHoldFallDbPerSecond / double (kTimerHz);
    const bool holding = analyzerHold.getToggleState();

    for (int i = 0; i < columns; ++i)
    {
        const double fallPerFrame = rookeq::spectrum::traceFallDbPerSecond (
                                         analyzerSmoothDb[size_t (i)], trackingDbPerSecond)
                                     / double (kTimerHz);
        const double oldTrace = analyzerTraceDb[size_t (i)];
        analyzerTraceDb[size_t (i)] =
            analyzerHasFrame ? rookeq::spectrum::traceStep (analyzerTraceDb[size_t (i)],
                                                            analyzerSmoothDb[size_t (i)],
                                                            fallPerFrame)
                             : analyzerSmoothDb[size_t (i)];

        if (analyzerHasFrame && std::isfinite (oldTrace)
                && oldTrace - analyzerTraceDb[size_t (i)] > 3.0)
            ROOKEQ_LOG (processorRef.diagnostics(),
                juce::String ("ANOMALY trace col=") + juce::String (i)
                    + " dropped " + juce::String (oldTrace - analyzerTraceDb[size_t (i)], 2)
                    + " dB in one frame (speed=" + juce::String (analyzerSpeed.getSelectedItemIndex())
                    + " fallPerFrame=" + juce::String (fallPerFrame, 3)
                    + " target=" + juce::String (analyzerSmoothDb[size_t (i)], 2)
                    + " oldTrace=" + juce::String (oldTrace, 2)
                    + " newTrace=" + juce::String (analyzerTraceDb[size_t (i)], 2) + ")",
                {});

        if (holding)
        {
            const double oldHold = analyzerHoldDb[size_t (i)];
            analyzerHoldDb[size_t (i)] =
                rookeq::spectrum::holdStep (analyzerHoldDb[size_t (i)],
                                            analyzerTraceDb[size_t (i)],
                                            analyzerHoldDwell[size_t (i)],
                                            holdDwellFrames, holdFallPerFrame);

            if (std::isfinite (oldHold) && oldHold - analyzerHoldDb[size_t (i)] > 2.0)
                ROOKEQ_LOG (processorRef.diagnostics(),
                    juce::String ("ANOMALY hold col=") + juce::String (i)
                        + " dropped " + juce::String (oldHold - analyzerHoldDb[size_t (i)], 2)
                        + " dB in one frame (speed=" + juce::String (analyzerSpeed.getSelectedItemIndex())
                        + " holdIdx=" + juce::String (analyzerHoldTime.getSelectedItemIndex())
                        + " dwellReset=" + juce::String (holdDwellFrames)
                        + " dwellFrames=" + juce::String (analyzerHoldDwell[size_t (i)])
                        + " oldHold=" + juce::String (oldHold, 2)
                        + " newHold=" + juce::String (analyzerHoldDb[size_t (i)], 2)
                        + " trace=" + juce::String (analyzerTraceDb[size_t (i)], 2)
                        + " hasFrame=" + juce::String (int (analyzerHasFrame)) + ")",
                    {});
        }

        if (compareTap != nullptr)
        {
            const double compareFall = rookeq::spectrum::traceFallDbPerSecond (
                analyzerCompareSmoothDb[size_t (i)], trackingDbPerSecond) / double (kTimerHz);
            analyzerCompareTraceDb[size_t (i)] = analyzerCompareHasFrame
                ? rookeq::spectrum::traceStep (analyzerCompareTraceDb[size_t (i)],
                                               analyzerCompareSmoothDb[size_t (i)], compareFall)
                : analyzerCompareSmoothDb[size_t (i)];
        }
    }

    rookeq::spectrum::runningMaxDb (analyzerHoldDb.data(), columns,
                                    rookeq::spectrum::kHoldDisplayHalfColumns,
                                    analyzerHoldMaxDb.data());
    rookeq::spectrum::smoothDb (analyzerHoldMaxDb.data(), columns,
                                rookeq::spectrum::kHoldDisplayHalfColumns,
                                analyzerHoldDisplayDb.data());

    analyzerFirstResolved =
        rookeq::spectrum::firstResolvedColumn (displaySampleRate, size, columns, xWarp());
    const int firstLive = analyzerFirstResolved;
    rookeq::spectrum::inferLowTailDb (analyzerTraceDb.data(), columns, firstLive,
                                      analyzerTraceTailDb.data());
    rookeq::spectrum::inferLowTailDb (analyzerHoldDisplayDb.data(), columns, firstLive,
                                      analyzerHoldTailDb.data());
    if (compareTap != nullptr)
        rookeq::spectrum::inferLowTailDb (analyzerCompareTraceDb.data(), columns, firstLive,
                                          analyzerCompareTraceTailDb.data());

    analyzerHasFrame = true;
    analyzerCompareHasFrame = compareTap != nullptr;
}

void RookEQEditor::drawAnalyzer (juce::Graphics& g, juce::Rectangle<int> a) const
{
    if (! analyzerHasFrame || analyzerColumns != a.getWidth() || a.getWidth() <= 1)
        return;

    const double y0 = double (a.getY()), h = double (a.getHeight());
    auto yFor = [&] (double db) {
        return float (y0 + (1.0 - juce::jlimit (0.0, 1.0, (db + 72.0) / 96.0)) * h);
    };

    const int firstLive = analyzerFirstResolved;

    const bool haveTail = firstLive > 0 && firstLive < analyzerColumns;
    const int  tailBoundary = haveTail ? firstLive : 0;
    auto dbAt = [&] (const std::vector<double>& measured,
                     const std::vector<double>& tail, int i) {
        return (i < tailBoundary) ? tail[size_t (i)] : measured[size_t (i)];
    };

    const int drawFrom = 0;
    const float xStart = float (a.getX() + drawFrom);
    const juce::Colour body (0xff92999f);

    if (analyzerCompareHasFrame)
    {
        juce::Path comparison;
        bool started = false;
        for (int i = drawFrom; i < analyzerColumns; ++i)
        {
            const double db = dbAt (analyzerCompareTraceDb, analyzerCompareTraceTailDb, i);
            if (db <= rookeq::spectrum::kAnalyzerFloorDb)
            {
                started = false;
                continue;
            }
            const juce::Point<float> p (float (a.getX() + i), yFor (db));
            if (! started) { comparison.startNewSubPath (p); started = true; }
            else            comparison.lineTo (p);
        }
        g.setColour (juce::Colour (0xff6f879b).withAlpha (0.72f));
        g.strokePath (comparison, juce::PathStrokeType (1.0f));
    }

    juce::Path trace;
    trace.startNewSubPath (xStart, float (a.getBottom()));
    for (int i = drawFrom; i < analyzerColumns; ++i)
        trace.lineTo (float (a.getX() + i),
                      yFor (dbAt (analyzerTraceDb, analyzerTraceTailDb, i)));
    trace.lineTo (float (a.getRight() - 1), float (a.getBottom()));
    trace.closeSubPath();

    g.setGradientFill (juce::ColourGradient (body.withAlpha (0.13f), float (a.getX()), float (y0 + h * 0.4),
                                                body.withAlpha (0.015f), float (a.getX()), float (a.getBottom()), false));
    g.fillPath (trace);

    if (haveTail)
        g.setGradientFill (juce::ColourGradient (
            body.withAlpha (0.16f), float (a.getX()),          0.0f,
            body.withAlpha (0.28f), float (a.getX() + firstLive), 0.0f, false));
    else
        g.setColour (body.withAlpha (0.28f));
    g.strokePath (trace, juce::PathStrokeType (1.0f));

    if (analyzerHold.getToggleState())
    {
        juce::Path held;
        bool started = false;
        for (int i = drawFrom; i < analyzerColumns; ++i)
        {
            const double db = dbAt (analyzerHoldDisplayDb, analyzerHoldTailDb, i);
            if (db <= rookeq::spectrum::kAnalyzerFloorDb)
            {
                started = false;
                continue;
            }
            const juce::Point<float> p (float (a.getX() + i), yFor (db));
            if (! started) { held.startNewSubPath (p); started = true; }
            else            held.lineTo (p);
        }
        g.setColour (juce::Colour (0xffd6e2ec).withAlpha (0.55f));
        g.strokePath (held, juce::PathStrokeType (1.0f));
    }
}

juce::String RookEQEditor::MeterState::peakText() const
{
    if (peak <= 0.0f) return juce::String::fromUTF8 ("-\xe2\x88\x9e");
    const int tenths = juce::roundToInt (200.0f * std::log10 (peak));
    return (tenths > 0 ? "+" : "") + juce::String (tenths / 10.0, 1);
}

bool RookEQEditor::updateMeter (MeterState& m, rookeq::LevelProbe& probe)
{
    static_assert (kMeterHoldTicks == ticksFor (1.2));
    bool changed = false;
    float loudest = 0;

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto oldDb = m.db[ch], oldHold = m.holdDb[ch];
        const bool wasClipped = m.clipped[ch];
        const float lin = probe.drain (ch);
        loudest = juce::jmax (loudest, lin);
        const float db = lin > 0.0f ? juce::Decibels::gainToDecibels (lin, kMeterFloorDb)
                                    : kMeterFloorDb;

        m.db[ch] = db > m.db[ch] ? db
                                 : juce::jmax (kMeterFloorDb, m.db[ch] - kMeterFallPerTick);

        if (lin >= 1.0f)
            m.clipped[ch] = true;

        if (db >= m.holdDb[ch])
        {
            m.holdDb[ch] = db;
            m.holdTicks[ch] = kMeterHoldTicks;
        }
        else if (--m.holdTicks[ch] <= 0)
        {
            m.holdDb[ch] = juce::jmax (kMeterFloorDb, m.holdDb[ch] - kMeterFallPerTick);
        }
        changed |= oldDb != m.db[ch] || oldHold != m.holdDb[ch] || wasClipped != m.clipped[ch];
    }

    // The number follows measured samples, including quiet peaks below the bar scale.
    m.recentPeaks[m.nextPeak] = loudest;
    m.nextPeak = (m.nextPeak + 1) % m.recentPeaks.size();
    const float previous = m.peak;
    m.peak = *std::max_element (m.recentPeaks.begin(), m.recentPeaks.end());
    return changed || m.peak != previous;
}

void RookEQEditor::drawMeter (juce::Graphics& g, juce::Rectangle<int> area,
                              const MeterState& m) const
{
    if (area.isEmpty())
        return;
    auto row = meterPeakRow (area);
    const auto units = row.removeFromRight (26);
    g.setColour (m.peak >= 1.0f ? juce::Colour (0xffff7974) : theme().text);
    g.setFont (m.peak > 0 ? rookeq::numericFont (14.0f) : rookeq::bodyFont (17.0f));
    g.drawFittedText (m.peakText(), row.withTrimmedRight (3), juce::Justification::centredRight, 1);
    g.setColour (theme().textDim);
    g.setFont (rookeq::bodyFont (11.5f));
    g.drawText ("dBFS", units, juce::Justification::centredLeft);

    const auto toY = [&] (float db)
    {
        const float divisions = rookeq::curve::meterDivisions (db);
        return float (area.getY() - 10) + divisions * float (area.getHeight()) / 6.0f;
    };
    g.setColour (theme().accent);
    g.fillRect (float (area.getX()), toY (0.0f), 25.0f, 1.6f);
    g.setFont (rookeq::bodyFont (12.0f));
    for (float db : { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -60.0f })
    {
        const float y = toY (db);
        g.setColour (juce::Colour (0xff687178));
        g.drawHorizontalLine (int (y), float (area.getRight() + 4), float (area.getRight() + 10));
        g.setColour (theme().textDim);
        g.drawText (juce::String (int (db)), area.getRight() + 14, int (y) - 7, 26, 14, juce::Justification::centredLeft);
    }
    for (int channel = 0; channel < 2; ++channel)
    {
        const float x = float (area.getX() + channel * 15);
        const juce::Rectangle<float> lane (x, float (area.getY()), 11, float (area.getHeight()));
        g.setColour (juce::Colour (0xff202428));
        g.fillRect (lane);
        const auto active = lane.withTop (m.db[channel] <= -60.0f ? lane.getBottom()
                                          : juce::jmax (lane.getY(), toY (m.db[channel])));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff696f75), x, active.getY(),
                                                juce::Colour (0xff42484e), x + 11, active.getBottom(), false));
        if (! active.isEmpty()) g.fillRect (active);
        const auto hot = active.withBottom (juce::jmin (active.getBottom(), toY (-12)));
        if (! hot.isEmpty())
        {
            g.setGradientFill (juce::ColourGradient (theme().accent.darker (0.3f), x, hot.getY(),
                                                    theme().accent, x + 11, hot.getBottom(), false));
            g.fillRect (hot);
        }
        if (m.holdDb[channel] > -60)
        {
            g.setColour (juce::Colour (0xffc7cbcd));
            g.fillRect (x, juce::jlimit (lane.getY(), lane.getBottom() - 1, toY (m.holdDb[channel])), 11.0f, 1.0f);
        }
        if (m.clipped[channel])
        {
            g.setColour (juce::Colour (rookeq::kBrandRedArgb));
            g.fillRect (x, lane.getY(), 11.0f, 3.0f);
        }
    }
}

namespace
{
    constexpr int kTagPad = 8, kTagRowH = 28;
    constexpr int kTagExpandedPad = 6;
    constexpr int kTagExpandedRowH = 24;
    constexpr int kTagDynControlH = 24;
    constexpr int kTagDynGap = 4;
    constexpr int kTagDynValueGap = 4;
    constexpr int kTagDynValueW = 105;
    constexpr int kTagDynSmallKnobW = 52;
    constexpr int kTagDynKnobRowH = 56;
    constexpr int kTagDynSectionGap = 4;
    constexpr int kTagDynBodyGap = 2;
}

int RookEQEditor::BandTag::wantedHeight() const
{
    int height = dynExpanded ? kTagExpandedRowH : kTagRowH;
    int extra = 0;
    if (dynExpanded)
    {
        height += kTagDynControlH + kTagDynBodyGap;
        extra += kTagDynSectionGap + kTagDynKnobRowH;
    }
    return 2 * (dynExpanded ? kTagExpandedPad : kTagPad) + height + extra;
}

void RookEQEditor::BandTag::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto& th = owner->theme();
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    g.fillRoundedRectangle (bounds.translated (0.0f, 2.0f).reduced (1.5f),
                            rookeq::kChromeCornerRadius);
    juce::ColourGradient surface (th.cardBg.brighter (0.07f), bounds.getCentreX(), bounds.getY(),
                                  th.cardBg.darker (0.17f), bounds.getCentreX(), bounds.getBottom(), false);
    g.setGradientFill (surface);
    g.fillRoundedRectangle (bounds.reduced (1.0f), rookeq::kChromeCornerRadius);
    g.setColour (th.text.withAlpha (0.08f));
    g.drawHorizontalLine (2, bounds.getX() + 8.0f, bounds.getRight() - 8.0f);
    g.setColour (bandColour.withAlpha (0.85f));
    g.drawRoundedRectangle (bounds.reduced (0.75f), rookeq::kChromeCornerRadius, 1.5f);

    const int labelRight = dynExpandBtn.getX() - 6;
    const int pad = dynExpanded ? kTagExpandedPad : kTagPad;
    if (shownBand >= 0 && labelRight > pad)
    {
        auto labelArea = juce::Rectangle<int> (pad + 4, pad,
                                                labelRight - pad - 4,
                                                dynExpanded ? kTagExpandedRowH : kTagRowH);
        g.setColour (bandColour);
        g.setFont (rookeq::displayFont (10.5f).withExtraKerningFactor (0.08f));
        g.drawText ("BAND " + juce::String (shownBand + 1), labelArea.removeFromTop (15),
                    juce::Justification::centredLeft);
        g.setColour (th.textDim.withAlpha (0.72f));
        g.setFont (rookeq::bodyFont (8.0f));
        g.drawText ("DYNAMICS", labelArea, juce::Justification::centredLeft);
    }
}

void RookEQEditor::BandTag::paintOverChildren (juce::Graphics& g)
{
    if (! dynExpanded)
        return;

    g.setColour (owner->theme().border.withAlpha (0.65f));
    g.drawHorizontalLine (kTagExpandedPad + kTagExpandedRowH + kTagDynSectionGap / 2,
                          float (kTagExpandedPad), float (getWidth() - kTagExpandedPad));
}

void RookEQEditor::BandTag::resized()
{
    auto r = getLocalBounds().reduced (dynExpanded ? kTagExpandedPad : kTagPad);

    dynAuditionBtn.setVisible (dynExpanded);
    const int headerH = dynExpanded ? kTagExpandedRowH : kTagRowH;
    auto topControls = r.removeFromTop (headerH);
    listenBtn.setBounds (topControls.removeFromRight (headerH));
    topControls.removeFromRight (4);
    dynExpandBtn.setBounds (topControls.removeFromRight (headerH));

    dynOnBtn.setVisible (dynExpanded);
    dynExternal.setVisible (dynExpanded);
    dynMeter.setVisible (dynExpanded);
    for (auto* sl : { &dynAttack, &dynRelease })
        sl->setVisible (dynExpanded);
    for (auto* lab : { &dynAttackLab, &dynReleaseLab })
        lab->setVisible (dynExpanded);
    for (auto* lab : { &dynMaxValue, &dynNowValue, &dynThresholdValue })
        lab->setVisible (dynExpanded);

    if (dynExpanded)
    {
        r.removeFromTop (kTagDynSectionGap);
        constexpr int kControlW = 36, kControlGap = 6;
        constexpr int controlsW = 3 * kControlW + 2 * kControlGap;
        auto controls = r.removeFromTop (kTagDynControlH)
                         .withSizeKeepingCentre (controlsW, kTagDynControlH);
        dynOnBtn.setBounds (controls.removeFromLeft (kControlW));
        controls.removeFromLeft (kControlGap);
        dynExternal.setBounds (controls.removeFromLeft (kControlW));
        controls.removeFromLeft (kControlGap);
        dynAuditionBtn.setBounds (controls.removeFromLeft (kControlW));

        r.removeFromTop (kTagDynBodyGap);

        constexpr int kMeterW = int (DynMeter::kBarW + DynMeter::kBallDiameter);
        constexpr int kClusterW = kMeterW + kTagDynValueGap + kTagDynValueW
                                 + kTagDynGap
                                 + kTagDynSmallKnobW + kTagDynGap + kTagDynSmallKnobW;
        auto cluster = r.removeFromTop (kTagDynKnobRowH)
                        .withSizeKeepingCentre (kClusterW, kTagDynKnobRowH);

        dynMeter.setBounds (cluster.removeFromLeft (kMeterW));
        cluster.removeFromLeft (kTagDynValueGap);
        auto values = cluster.removeFromLeft (kTagDynValueW)
                        .withSizeKeepingCentre (kTagDynValueW, 54);
        dynMaxValue.setBounds (values.removeFromTop (18));
        dynNowValue.setBounds (values.removeFromTop (18));
        dynThresholdValue.setBounds (values.removeFromTop (18));
        cluster.removeFromLeft (kTagDynGap);

        for (const std::pair<juce::Slider*, juce::Label*>& pr :
             { std::pair<juce::Slider*, juce::Label*> { &dynAttack, &dynAttackLab },
               std::pair<juce::Slider*, juce::Label*> { &dynRelease, &dynReleaseLab } })
        {
            auto col = cluster.removeFromLeft (kTagDynSmallKnobW);
            cluster.removeFromLeft (kTagDynGap);
            pr.first->setBounds (col.removeFromTop (kTagDynKnobRowH - 14));
            pr.second->setBounds (col);
        }
    }
}

void RookEQEditor::BandTag::mouseDown (const juce::MouseEvent&)
{
    if (onBodyClick)
        onBodyClick();
}

float RookEQEditor::BandTag::DynMeter::yFor (float db) const noexcept
{
    const auto b = getLocalBounds().toFloat();
    const float t = juce::jlimit (0.0f, 1.0f, (db - kFloorDb) / (kCeilDb - kFloorDb));
    return b.getBottom() - t * b.getHeight();
}

void RookEQEditor::BandTag::DynMeter::paint (juce::Graphics& g)
{
    const auto bar = getLocalBounds().toFloat().removeFromLeft (kBarW);

    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (bar, 2.0f);

    const float thY  = thresholdSlider != nullptr
                      ? yFor (float (thresholdSlider->getValue())) : bar.getBottom();
    const float envY = yFor (float (envelopeDb));

    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.fillRect (juce::Rectangle<float> (bar.getX(), envY, bar.getWidth(), bar.getBottom() - envY));

    if (envY < thY)
    {
        g.setColour (bandColour.withAlpha (0.65f));
        g.fillRect (juce::Rectangle<float> (bar.getX(), envY, bar.getWidth(), thY - envY));
    }

    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.fillRect (juce::Rectangle<float> (bar.getX(), thY - 1.0f, bar.getWidth(), 2.0f));

    const juce::Rectangle<float> ball (bar.getRight() - 1.0f, thY - 0.5f * kBallDiameter,
                                       kBallDiameter, kBallDiameter);
    g.setColour (bandColour);
    g.fillEllipse (ball);
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.drawEllipse (ball, 1.2f);
}

void RookEQEditor::BandTag::DynMeter::dragTo (const juce::MouseEvent& e)
{
    if (thresholdSlider == nullptr)
        return;
    const auto b = getLocalBounds().toFloat();
    const float t = juce::jlimit (0.0f, 1.0f, (b.getBottom() - float (e.position.y)) / b.getHeight());
    const double db = double (kFloorDb) + double (t) * double (kCeilDb - kFloorDb);
    thresholdSlider->setValue (db, juce::sendNotificationSync);
}

void RookEQEditor::BandTag::DynMeter::mouseDown (const juce::MouseEvent& e)
{
    if (onDragStart)
        onDragStart();
    dragTo (e);
}

void RookEQEditor::BandTag::DynMeter::mouseDrag (const juce::MouseEvent& e)
{
    dragTo (e);
}

void RookEQEditor::BandTag::DynMeter::mouseUp (const juce::MouseEvent&)
{
    if (onDragEnd)
        onDragEnd();
}

void RookEQEditor::BandTag::DynMeter::setThreshold (double value)
{
    if (thresholdSlider == nullptr || ! isEnabled()) return;
    juce::Slider::ScopedDragNotification gesture (*thresholdSlider);
    thresholdSlider->setValue (value, juce::sendNotificationSync);
}

bool RookEQEditor::BandTag::DynMeter::keyPressed (const juce::KeyPress& key)
{
    if (thresholdSlider == nullptr || ! isEnabled()) return false;
    const double step = key.getModifiers().isShiftDown() ? 0.1 : 1.0;
    if (key.isKeyCode (juce::KeyPress::upKey)) setThreshold (thresholdSlider->getValue() + step);
    else if (key.isKeyCode (juce::KeyPress::downKey)) setThreshold (thresholdSlider->getValue() - step);
    else if (key.isKeyCode (juce::KeyPress::homeKey)) setThreshold (thresholdSlider->getMinimum());
    else if (key.isKeyCode (juce::KeyPress::endKey)) setThreshold (thresholdSlider->getMaximum());
    else return false;
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> RookEQEditor::BandTag::DynMeter::createAccessibilityHandler()
{
    struct Value final : juce::AccessibilityValueInterface
    {
        explicit Value (DynMeter& m) : meter (m) {}
        bool isReadOnly() const override { return ! meter.isEnabled(); }
        double getCurrentValue() const override
        { return meter.thresholdSlider != nullptr ? meter.thresholdSlider->getValue() : kFloorDb; }
        juce::String getCurrentValueAsString() const override
        { return juce::String (getCurrentValue(), 1) + " dBFS"; }
        void setValue (double v) override { meter.setThreshold (v); }
        void setValueAsString (const juce::String& v) override { setValue (v.getDoubleValue()); }
        AccessibleValueRange getRange() const override { return { { kFloorDb, kCeilDb }, 1.0 }; }
        DynMeter& meter;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
        juce::AccessibilityActions{}, juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
}

void RookEQEditor::trackFieldGesture (FieldGesture& field, juce::Slider& slider,
                                      const int& shownBand, const char* param)
{
    slider.onDragStart = [&field, &slider, &shownBand, param]
    {
        field = { &slider, shownBand, param };
    };
    slider.onDragEnd = [&field, &slider]
    {
        if (field.slider == &slider)
            field = {};
    };
}

void RookEQEditor::endFieldGesture (FieldGesture& field)
{
    if (field.slider != nullptr && field.band >= 0 && field.param.isNotEmpty())
        if (auto* p = bandParam (field.band, field.param.toRawUTF8()))
            p->endChangeGesture();
    field = {};
}

void RookEQEditor::endGlobalFieldGestures()
{
    for (auto& id : globalDragParam)
    {
        if (id.isNotEmpty())
            if (auto* p = processorRef.state().getParameter (id))
                p->endChangeGesture();
        id.clear();
    }
}

bool RookEQEditor::tagFieldBusy() const
{
    if (! tag.isVisible())
        return false;

    if (auto* f = juce::Component::getCurrentlyFocusedComponent();
        f != nullptr && dynamic_cast<juce::TextEditor*> (f) != nullptr
        && tag.isParentOf (f))
        return true;

    return tag.isMouseButtonDown (true);
}

bool RookEQEditor::tagInUse() const
{
    return tag.isVisible()
        && (tag.isMouseOverOrDragging (true) || tag.hasKeyboardFocus (true) || tagFieldBusy());
}

void RookEQEditor::refreshTag()
{
    int want = drag.band >= 0 ? drag.band
             : tagInUse() ? tag.shownBand : chromeBand;

    if (want >= 0 && (! handles[size_t (want)].live || ! handles[size_t (want)].inView))
        want = -1;

    if (want < 0)
    {
        if (tagLingerTicks > 0 && tag.shownBand >= 0
            && handles[size_t (tag.shownBand)].live)
        {
            --tagLingerTicks;
            want = tag.shownBand;
        }
    }
    else
        tagLingerTicks = ticksFor (0.25);

    if (want >= 0 && ! rookeq::shapeUsesGain (bandFromParams (want).shape)
        && processorRef.auditionBand.load (std::memory_order_relaxed) == want)
        processorRef.auditionBand.store (-1, std::memory_order_relaxed);

    tagWanted = (want >= 0) && ! curveArea.isEmpty();
    tagAlpha  = rookeq::curve::fadeToward (tagAlpha, tagWanted ? 1.0 : 0.0,
                                           kTagFadeInStep, kTagFadeOutStep);

    if (! tagWanted)
    {
        tag.dynExpanded = false;
        listenPlacementBand = -1;
        if (tagAlpha <= 0.0)
        {
            tag.setVisible (false);
        }
        else if (tag.isVisible())
        {
            tag.setInterceptsMouseClicks (false, false);
            tag.setAlpha (float (tagAlpha));
            if (tag.shownBand >= 0 && ! curveArea.isEmpty())
            {
                const auto& h = handles[size_t (tag.shownBand)];
                const auto p = rookeq::curve::tagPosition (h.pos.x, h.pos.y,
                                                           tag.wantedWidth(), tag.wantedHeight(),
                                                           curveArea.getX(), curveArea.getY(),
                                                           curveArea.getWidth(), curveArea.getHeight(),
                                                           kTagGap);
                tag.setBounds (int (std::lround (p.x)), int (std::lround (p.y)),
                               tag.wantedWidth(), tag.wantedHeight());
            }
        }
        return;
    }

    const rookeq::Band b = bandFromParams (want);

    if (want != tag.shownBand)
    {
        tag.dynExpanded = false;
        listenPlacementBand = -1;
        auto& s = processorRef.state();
        const juce::String pre = "b" + juce::String (want + 1) + "_";
        tag.dynOnAtt.reset(); tag.dynThresholdAtt.reset();
        tag.dynAttackAtt.reset(); tag.dynReleaseAtt.reset();
        tag.dynExternalAtt.reset();
        tag.dynOnAtt        = std::make_unique<ButtonAttach> (s, pre + "dynon",     tag.dynOnBtn);
        tag.dynThresholdAtt = std::make_unique<SliderAttach> (s, pre + "dynthresh", tag.dynThreshold);
        tag.dynAttackAtt    = std::make_unique<SliderAttach> (s, pre + "dynattack", tag.dynAttack);
        tag.dynReleaseAtt   = std::make_unique<SliderAttach> (s, pre + "dynrelease",tag.dynRelease);
        tag.dynExternalAtt  = std::make_unique<ButtonAttach> (s, pre + "dynext",    tag.dynExternal);
        tag.shownBand = want;
        if (shapePickerOpen)
            closeShapePicker();
        if (slopePickerOpen)
            closeSlopePicker();
        processorRef.auditionBand.store (-1, std::memory_order_relaxed);
    }

    const bool dynamicsAvailable = rookeq::shapeUsesGain (b.shape);
    if (! dynamicsAvailable)
        tag.dynExpanded = false;
    tag.dynExpandBtn.setToggleState (b.dynOn, juce::dontSendNotification);
    tag.dynExpandBtn.setTooltip (tag.dynExpanded ? "Hide this band's dynamics controls"
                                                 : "Show this band's dynamics controls");
    tag.dynExpandBtn.setEnabled (dynamicsAvailable);
    tag.listenBtn.setEnabled (b.shape != rookeq::Shape::tiltShelf);
    tag.listenBtn.setToggleState (listenHeldBand >= 0 && listenHeldBand == tag.shownBand,
                                  juce::dontSendNotification);

    tag.dynAuditionBtn.setToggleState (
        tag.shownBand >= 0
            && processorRef.auditionBand.load (std::memory_order_relaxed) == tag.shownBand,
        juce::dontSendNotification);

    tag.bandColour = theme().accent;
    tag.dynMeter.bandColour = tag.bandColour;
    tag.dynMeter.envelopeDb = double (processorRef.liveDynamicEnvelopeDb (want));
    tag.dynMaxValue.setText (
        "Max " + juce::String (rookeq::format::signedDecibels (b.gainDb)) + " dB",
        juce::dontSendNotification);

    const bool sidechainAvailable = processorRef.sidechainAnalyzerAvailable();
    if (! sidechainAvailable
        && processorRef.auditionBand.load (std::memory_order_relaxed) == tag.shownBand)
        processorRef.auditionBand.store (-1, std::memory_order_relaxed);
    if (tag.sidechainAvailable != sidechainAvailable)
    {
        tag.sidechainAvailable = sidechainAvailable;
        tag.resized();
    }
    juce::String sidechainTip = "Sidechain bus unavailable in the current host routing";
    if (sidechainAvailable)
    {
        const float peak = juce::jmax (processorRef.sidechainLevels().drain (0),
                                      processorRef.sidechainLevels().drain (1));
        if (peak > juce::Decibels::decibelsToGain (-90.0f))
        {
            const auto db = juce::Decibels::gainToDecibels (peak);
            sidechainTip = "External sidechain peak " + juce::String (db, 1) + " dBFS";
        }
        else
        {
            sidechainTip = "Sidechain bus available, with no signal above -90 dBFS";
        }
    }
    tag.dynExternal.setButtonText ("SC");
    tag.dynExternal.setTooltip (sidechainTip);
    tag.dynAuditionBtn.setTooltip ("Listen to the sidechain input. Hold to audition. " + sidechainTip);
    tag.dynExternal.setVisible (tag.dynExpanded);
    tag.dynAuditionBtn.setVisible (tag.dynExpanded);
    tag.dynExternal.setEnabled (sidechainAvailable);
    tag.dynAuditionBtn.setEnabled (sidechainAvailable);
    tag.dynExternal.setAlpha (sidechainAvailable ? 1.0f : 0.65f);
    tag.dynAuditionBtn.setAlpha (sidechainAvailable ? 1.0f : 0.65f);
    const bool dynamicActive = b.enabled && b.dynOn && rookeq::shapeUsesGain (b.shape)
        && processorRef.state().getRawParameterValue ("bypass")->load() < 0.5f;
    tag.dynNowValue.setText (
        dynamicActive
            ? "Now " + juce::String (rookeq::format::signedDecibels (
                  processorRef.liveDynamicOffsetDb (want))) + " dB"
            : "Now inactive",
        juce::dontSendNotification);
    tag.dynNowValue.setColour (juce::Label::textColourId,
                               dynamicActive ? tag.bandColour : theme().textDim);
    tag.dynThresholdValue.setText (
        "Threshold " + juce::String (rookeq::format::decibels (b.dynThresholdDb)) + " dBFS",
        juce::dontSendNotification);
    tag.dynMeter.repaint();

    const int tagW = tag.wantedWidth();
    const int tagH = tag.wantedHeight();
    if (listenPlacementBand == want && tag.isVisible())
    {
        const auto& h = handles[size_t (want)];
        const int x = juce::jlimit (curveArea.getX(),
                                    juce::jmax (curveArea.getX(), curveArea.getRight() - tagW),
                                    listenTagStartX + int (std::lround (double (h.pos.x) - listenStartX)));
        const int y = juce::jlimit (curveArea.getY(),
                                    juce::jmax (curveArea.getY(), curveArea.getBottom() - tagH),
                                    listenTagLockedY);
        tag.setBounds (x, y, tagW, tagH);
    }
    else if (drag.band < 0 && tagInUse() && tag.isVisible())
    {
        const int x = juce::jlimit (curveArea.getX(),
                                    juce::jmax (curveArea.getX(), curveArea.getRight() - tagW),
                                    tag.getX());
        const int y = juce::jlimit (curveArea.getY(),
                                    juce::jmax (curveArea.getY(), curveArea.getBottom() - tagH),
                                    tag.getY());
        tag.setBounds (x, y, tagW, tagH);
    }
    else
    {
        const auto& h = handles[size_t (want)];
        const bool anchorMoved = std::abs (h.pos.x - tagAnchor.x) > 0.5f
                              || std::abs (h.pos.y - tagAnchor.y) > 0.5f;
        if (! tag.isVisible() || want != tagPlacedBand || anchorMoved)
        {
            const auto p = rookeq::curve::tagPosition (h.pos.x, h.pos.y,
                                                       tagW, tagH,
                                                       curveArea.getX(), curveArea.getY(),
                                                       curveArea.getWidth(), curveArea.getHeight(),
                                                       kTagGap);
            tag.setBounds (int (std::lround (p.x)), int (std::lround (p.y)), tagW, tagH);
            tagAnchor = h.pos;
            tagPlacedBand = want;
        }
        else
        {
            const int x = juce::jlimit (curveArea.getX(),
                                        juce::jmax (curveArea.getX(), curveArea.getRight() - tagW),
                                        tag.getX());
            const int y = juce::jlimit (curveArea.getY(),
                                        juce::jmax (curveArea.getY(), curveArea.getBottom() - tagH),
                                        tag.getY());
            tag.setBounds (x, y, tagW, tagH);
        }
    }
    if (drag.band == want && rookeq::shapeUsesSlope (b.shape))
    {
        const auto readout = cutFrequencyReadoutBounds (want, curveArea).expanded (4.0f);
        if (tag.getBounds().toFloat().intersects (readout))
        {
            const int above = int (std::floor (readout.getY())) - tagH;
            const int y = above >= curveArea.getY() ? above : int (std::ceil (readout.getBottom()));
            tag.setTopLeftPosition (tag.getX(), juce::jlimit (curveArea.getY(),
                                     curveArea.getBottom() - tagH, y));
        }
    }
    tag.setInterceptsMouseClicks (true, true);
    tag.setAlpha (float (tagAlpha));
    tag.setVisible (true);
}

namespace
{
}

RookEQEditor::BandOverview::BandOverview()
{
    for (int i = 0; i < int (buttons.size()); ++i)
    {
        auto& button = buttons[size_t (i)];
        button.overview = this;
        button.band = i;
        addAndMakeVisible (button);
    }
}

void RookEQEditor::BandOverview::paint (juce::Graphics& g)
{
    if (owner == nullptr)
        return;

    const auto& th = owner->theme();
    g.setColour (th.accent);
    juce::GlyphArrangement heading;
    heading.addFittedText (rookeq::numericFont (21.0f).withExtraKerningFactor (0.015f),
                           owner->selectedBand < 0 ? "BANDS" : "BAND " + juce::String (owner->selectedBand + 1),
                           0, 3, float (getWidth() - 56), 26, juce::Justification::centredLeft, 1);
    juce::Path headingPath;
    heading.createPath (headingPath);
    g.fillPath (headingPath);
    g.strokePath (headingPath, juce::PathStrokeType (0.3f, juce::PathStrokeType::curved));
}

void RookEQEditor::BandOverview::resized()
{
    if (owner != nullptr)
        owner->panel.deleteBtn.setBounds (getWidth() - 50, 4, 50, 25);
    const int cellW = (getWidth() - (kBandColumns - 1) * kGridGap) / kBandColumns;

    for (int i = 0; i < int (buttons.size()); ++i)
    {
        buttons[size_t (i)].setBounds ((i % kBandColumns) * (cellW + kGridGap),
                                        kGridTop + (i / kBandColumns) * (kGridRow + kGridGap),
                                        cellW, kGridRow);
    }
}

void RookEQEditor::BandOverview::BandButton::paintButton (
    juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    if (overview == nullptr || overview->owner == nullptr)
        return;

    const auto& th = overview->owner->theme();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    rookeq::gauge::well (g, bounds, th, selected);
    if (occupied) buttonFeedback (g, bounds, isMouseOverButton, isButtonDown);
    const float opacity = ! occupied ? 0.35f : (bandEnabled ? 0.87f : 0.58f);
    g.setColour (th.text.withMultipliedAlpha (opacity));
    g.setFont (rookeq::numericFont (15.0f));
    g.drawText (juce::String (band + 1), getLocalBounds(), juce::Justification::centred);
    if (occupied)
    {
        g.setColour (th.placement[size_t (placement)].withAlpha (bandEnabled ? 0.75f : 0.3f));
        g.fillRect (bounds.getX() + 4, bounds.getBottom() - 3, 7.0f, 1.0f);
        if (dynamicsOn) g.fillEllipse (bounds.getRight() - 5, bounds.getY() + 3, 2.5f, 2.5f);
    }
}

void RookEQEditor::BandPanel::paint (juce::Graphics& g)
{
    const auto& th = owner->theme();
    const int outputX = owner->saturationStyle.getX();
    const int inner = filterLab.getRight() + filterLab.getX();
    const int last = getWidth() - getX() - 1;
    g.setColour (juce::Colour (0xff363b3e));
    for (int x : { 0, inner, last - inner, last })
        g.drawVerticalLine (x, 7, 121);
    g.setColour (th.textDim);
    g.setFont (rookeq::bodyFont (14.0f));
    g.drawText ("SOFT SATURATION", outputX, 0, owner->saturationDrive.getRight() - outputX, 18,
                juce::Justification::centred);
    g.setFont (rookeq::bodyFont (11.0f));
    const char* ends[][2] = { {"20", "20k"}, {"-30", "+30"}, {"0.025", "40"} };
    int i = 0;
    for (auto* slider : { &freq, &gain, &q })
    {
        g.drawText (ends[i][0], slider->getX() + 1, 83, 30, 13, juce::Justification::centredLeft);
        g.drawText (ends[i][1], slider->getRight() - 31, 83, 30, 13, juce::Justification::centredRight);
        ++i;
    }
}

void RookEQEditor::BandPanel::layoutControls (int cell, int inset)
{
    const int bank = gridWidth (kFilterColumns, cell);
    const int inner = bank + 2 * inset;
    // The panel starts after Bands. Reserve the same width at the opposite end.
    const int outputEdge = getWidth() - getX();
    const int right = getWidth() - inset;
    const int outputX = outputEdge + inset;
    const int modeX = outputX - inner;
    const int centre = outputEdge / 2;
    const int pitch = juce::roundToInt (float (outputEdge - 2 * inner) / 3.0f);

    for (auto* label : { &filterLab, &freqLab, &gainLab, &qLab, &modeLab, &slopeLab })
    {
        label->setFont (rookeq::bodyFont (14.0f));
        label->setJustificationType (juce::Justification::centred);
    }
    filterLab.setBounds (inset, 0, bank, 18);
    for (int slot = 0; slot < 8; ++slot)
        filterButtons[size_t (slot)].setBounds (inset + (slot % kFilterColumns) * (cell + kGridGap),
                                                kGridTop + (slot / kFilterColumns) * (kGridRow + kGridGap), cell, kGridRow);
    int i = -1;
    for (auto pair : { std::pair<juce::Label*, juce::Slider*> { &freqLab, &freq }, { &gainLab, &gain }, { &qLab, &q } })
    {
        const int cx = centre + i * pitch;
        pair.first->setBounds (cx - 45, 0, 90, 18);
        pair.second->setBounds (cx - 45, 16, 90, 104);
        ++i;
    }
    modeLab.setBounds (modeX, 0, bank, 18);
    modeBox.setBounds (modeX, 23, bank, 30);
    slopeLab.setBounds (modeX, 65, bank, 18);
    slopeBox.setBounds (modeX, 88, bank, 30);
    const int driveWidth = juce::jlimit (106, 126, (right - outputX) / 2);
    owner->saturationStyle.setBounds (outputX, 23, right - outputX - driveWidth - 8, 30);
    owner->saturationDrive.setBounds (right - driveWidth, 18, driveWidth, 40);
    owner->updateLink.setBounds (right - 108, 62, 108, 20);
    juce::Rectangle<int> actions (outputX, slopeBox.getY(), right - outputX, slopeBox.getHeight());
    owner->linearPhase.setBounds (actions.removeFromLeft (74));
    owner->settingsButton.setBounds (actions.removeFromRight (26));
    actions.reduce (4, 0);
    owner->bypass.setBounds (actions.removeFromLeft ((actions.getWidth() - 4) / 2));
    owner->resetButton.setBounds (actions.withTrimmedLeft (4));
}

void RookEQEditor::AnalyzerPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (owner->theme().cardBg);
    g.fillRoundedRectangle (bounds, rookeq::kChromeCornerRadius);
    g.setColour (owner->theme().border.withAlpha (0.55f));
    g.drawRoundedRectangle (bounds.reduced (0.75f), rookeq::kChromeCornerRadius, 1.5f);
}

void RookEQEditor::AnalyzerPanel::resized()
{
    constexpr int kAPPad = 8, kAPHeaderH = 20, kAPHeaderGap = 6;
    constexpr int kAPRowH = 22, kAPRowGap = 4, kAPLabelW = 62;
    constexpr int kAPNumRows = 6;
    static_assert (kAPPad * 2 + kAPHeaderH + kAPHeaderGap
                       + kAPNumRows * kAPRowH + (kAPNumRows - 1) * kAPRowGap == kH,
                   "the analyzer panel's row arithmetic must sum to its own height");

    jassert (owner != nullptr);
    if (owner == nullptr)
        return;

    auto r = getLocalBounds().reduced (kAPPad);

    auto header = r.removeFromTop (kAPHeaderH);
    closeBtn.setBounds (header.removeFromRight (kAPHeaderH));
    title.setBounds (header);
    r.removeFromTop (kAPHeaderGap);

    auto row = [&] (juce::Label& lab, juce::Component& control)
    {
        auto cell = r.removeFromTop (kAPRowH);
        lab.setBounds (cell.removeFromLeft (kAPLabelW));
        control.setBounds (cell);
        r.removeFromTop (kAPRowGap);
    };

    {
        auto cell = r.removeFromTop (kAPRowH);
        onToggle.setBounds (cell.removeFromLeft (cell.getWidth() / 2));
        owner->analyzerFreeze.setBounds (cell);
    }
    r.removeFromTop (kAPRowGap);

    row (sourceLab, owner->analyzerSource);
    row (blockLab, owner->analyzerBlock);
    row (smoothLab, owner->analyzerSmooth);
    row (speedLab, owner->analyzerSpeed);

    {
        auto cell = r.removeFromTop (kAPRowH);
        owner->analyzerHold.setBounds (cell.removeFromLeft (kAPLabelW));
        owner->analyzerHoldTime.setBounds (cell);
        r.removeFromTop (kAPRowGap);
    }
}

bool RookEQEditor::panelInUse() const
{
    if (auto* f = juce::Component::getCurrentlyFocusedComponent();
        f != nullptr && dynamic_cast<juce::TextEditor*> (f) != nullptr
        && panel.isParentOf (f))
        return true;

    if (panel.isMouseButtonDown (true) || panel.deleteBtn.isMouseButtonDown())
        return true;

    return shapePickerOpen || slopePickerOpen;
}

bool RookEQEditor::analyzerPanelInUse() const
{
    if (! analyzerPanel.isVisible())
        return false;

    return analyzerSource.isPopupActive() || analyzerBlock.isPopupActive() || analyzerSmooth.isPopupActive()
        || analyzerSpeed.isPopupActive() || analyzerHoldTime.isPopupActive();
}

void RookEQEditor::refreshAnalyzerPanel()
{
    analyzerPanelAlpha = fadeTick (analyzerPanelAlpha, analyzerPanelWanted ? 1.0 : 0.0);

    if (! analyzerPanelWanted)
    {
        if (analyzerPanelAlpha <= 0.0)
        {
            analyzerPanel.setVisible (false);
        }
        else if (analyzerPanel.isVisible())
        {
            analyzerPanel.setInterceptsMouseClicks (false, false);
            analyzerPanel.setAlpha (float (analyzerPanelAlpha));
        }
        return;
    }

    analyzerPanel.setInterceptsMouseClicks (true, true);
    analyzerPanel.setAlpha (float (analyzerPanelAlpha));
    analyzerPanel.setVisible (true);
}

bool RookEQEditor::dynamicsTabOnScreen() const
{
    return tag.isVisible() && tagAlpha > 0.0 && tag.dynExpanded;
}

void RookEQEditor::refreshBandOverview()
{
    static const char* const placementNames[] = { "LR", "Mid", "Side" };
    const bool stereoBus = processorRef.getMainBusNumInputChannels() >= 2;

    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        auto& button = bandOverview.buttons[size_t (i)];
        const auto band = bandFromParams (i);
        const bool occupied = band.enabled || bandHasSavedSettings (band, i);
        const bool selectable = occupied
            && (stereoBus || band.placement == rookeq::Placement::stereo);
        const bool selected = selectedBand == i;
        const bool changed = button.placement != band.placement
            || button.occupied != occupied
            || button.bandEnabled != band.enabled
            || button.dynamicsOn != band.dynOn
            || button.selected != selected
            || button.isEnabled() != selectable;

        button.placement = band.placement;
        button.occupied = occupied;
        button.bandEnabled = band.enabled;
        button.dynamicsOn = band.dynOn;
        button.selected = selected;
        button.setEnabled (selectable);

        if (changed)
        {
            if (occupied)
            {
                const auto placement = placementNames[juce::jlimit (0, 2, int (band.placement))];
                button.setTooltip ("Band " + juce::String (i + 1) + ": " + placement
                    + (band.enabled ? ", on" : ", off")
                    + (band.dynOn ? ", dynamics on" : ", dynamics off"));
            }
            else
                button.setTooltip ("Band " + juce::String (i + 1) + ": unused");
            button.repaint();
            bandOverview.repaint();
        }
    }
}

void RookEQEditor::selectBandFromOverview (int band)
{
    if (band < 0 || band >= RookEQProcessor::numBands)
        return;

    const auto state = bandFromParams (band);
    if (! state.enabled && ! bandHasSavedSettings (state, band))
        return;
    if (processorRef.getMainBusNumInputChannels() < 2
        && state.placement != rookeq::Placement::stereo)
        return;

    setEditorViewMode (int (state.placement));
    selectedBand = band;
    updateHandlePositions();
    refreshBandOverview();
    refreshPanel();
    curveStaticLayer.repaint();
}

bool RookEQEditor::occludedByChrome (juce::Point<int> p) const
{
    return (tag.isVisible() && tagAlpha > 0.0 && tag.getBounds().contains (p))
        || (analyzerPanel.isVisible() && analyzerPanelAlpha > 0.0
            && analyzerPanel.getBounds().contains (p))
        || (rangeBox.isVisible() && rangeBox.getBounds().contains (p));
}

void RookEQEditor::refreshPanel()
{
    const bool wasActive = panel.active;
    const bool stereoBus = processorRef.getMainBusNumInputChannels() >= 2;
    panel.modeBox.setItemEnabled (2, stereoBus);
    panel.modeBox.setItemEnabled (3, stereoBus);

    int want = selectedBand;
    if (drag.band < 0 && listenHeldBand < 0 && panelInUse() && panel.shownBand >= 0)
        want = panel.shownBand;

    const bool haveBand = want >= 0;
    panel.active = haveBand;
    panel.filterLab.setEnabled (haveBand);
    panel.freqLab.setEnabled (haveBand);
    panel.freq.setEnabled (haveBand);
    panel.deleteBtn.setEnabled (haveBand);
    for (auto& button : panel.filterButtons)
        button.setEnabled (haveBand);

    // A slider caches its text until the value changes. Refresh when the placeholder changes.
    if (haveBand != wasActive)
        for (auto* sl : { &panel.freq, &panel.gain, &panel.q })
            sl->updateText();

    if (! haveBand)
    {
        for (juce::Component* c : std::initializer_list<juce::Component*> {
                 &panel.gain, &panel.q, &panel.slopeBox, &panel.gainLab, &panel.qLab, &panel.slopeLab })
            c->setEnabled (false);
        if (wasActive)
        {
            panel.deleteBtn.setToggleState (false, juce::dontSendNotification);
            panel.deleteBtn.setTooltip ("Select a band to turn it on or off");
            for (auto& button : panel.filterButtons)
                button.setToggleState (false, juce::dontSendNotification);
            panel.slopeBox.setSelectedId (0, juce::dontSendNotification);
            panel.shownShape = -1;
            panel.repaint();
        }
        return;
    }

    const rookeq::Band b = bandFromParams (want);
    const bool rewired = (want != panel.shownBand);

    if (rewired)
    {
        auto& s = processorRef.state();
        const juce::String pre = "b" + juce::String (want + 1) + "_";
        panel.freqAtt.reset(); panel.gainAtt.reset(); panel.qAtt.reset();
        panel.shapeAtt.reset();
        panel.freqAtt  = std::make_unique<SliderAttach> (s, pre + "freq",  panel.freq);
        panel.gainAtt  = std::make_unique<SliderAttach> (s, pre + "gain",  panel.gain);
        panel.qAtt     = std::make_unique<SliderAttach> (s, pre + "q",     panel.q);
        panel.shapeAtt = std::make_unique<ComboAttach>  (s, pre + "shape", panel.shape);

        for (auto& [sl, id] : { std::pair<juce::Slider*, juce::String> { &panel.freq, pre + "freq" },
                                { &panel.gain, pre + "gain" },
                                { &panel.q,    pre + "q" } })
        {
            if (s.getParameter (id) != nullptr)
                sl->textFromValueFunction = [this, sl, id] (double v)
                {
                    if (! panel.active || ! sl->isEnabled())
                        return juce::String ("--");
                    if (id.endsWith ("_freq")) return juce::String (v, std::abs (v - std::round (v)) < 0.01 ? 0 : 1) + " Hz";
                    if (id.endsWith ("_gain")) return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB";
                    return juce::String (v, 1);
                };
            sl->updateText();
        }

        panel.shownBand  = want;
        panel.shownShape = -1;
        if (shapePickerOpen)
            closeShapePicker();
        if (slopePickerOpen)
            closeSlopePicker();
    }

    panel.deleteBtn.setTooltip (b.enabled ? "Turn this band off - its settings are kept"
                                          : "Turn this band back on with its saved settings");
    panel.deleteBtn.setToggleState (b.enabled, juce::dontSendNotification);
    panel.slopeBtn.setButtonText (juce::String (int (b.slopeDbPerOct)) + " dB/oct");
    panel.bandColour = theme().placement[size_t (b.placement)];
    for (auto* sl : { &panel.freq, &panel.gain, &panel.q })
        sl->setColour (juce::Slider::rotarySliderFillColourId, theme().accent);

    const bool usesGain  = rookeq::shapeUsesGain  (b.shape);
    const bool usesQ     = rookeq::shapeUsesQ     (b.shape);
    const bool usesSlope = rookeq::shapeUsesSlope (b.shape);
    panel.gain.setEnabled (usesGain);
    panel.gain.setWantsKeyboardFocus (usesGain);
    panel.gainLab.setEnabled (usesGain);
    panel.q.setEnabled (usesQ);
    panel.q.setWantsKeyboardFocus (usesQ);
    panel.qLab.setEnabled (usesQ);
    panel.slopeBox.setEnabled (usesSlope);
    panel.slopeBox.setWantsKeyboardFocus (usesSlope);
    panel.slopeLab.setEnabled (usesSlope);
    panel.slopeBox.setSelectedId (usesSlope ? int (b.slopeDbPerOct) / 6 : 0,
                                  juce::dontSendNotification);

    const int shapeIdx = juce::jlimit (0, 7, int (b.shape));
    if (shapeIdx != panel.shownShape)
    {
        panel.shownShape = shapeIdx;
        panel.shapeBtn.shape = rookeq::Shape (shapeIdx);
        panel.shapeBtn.setTitle ("Filter type: " + juce::String (kShapeNames[shapeIdx]));
        panel.shapeBtn.setDescription ("Current filter type: " + juce::String (kShapeNames[shapeIdx]));
        panel.shapeBtn.setTooltip (juce::String (kShapeNames[shapeIdx]) + ": "
                                   + kShapeHints[shapeIdx] + ". Click to choose another filter type.");
        panel.shapeBtn.repaint();
        panel.gain.setAlpha (usesGain ? 1.0f : 0.45f);
        panel.gainLab.setAlpha (usesGain ? 1.0f : 0.45f);
        panel.q.setAlpha (usesQ ? 1.0f : 0.45f);
        panel.qLab.setAlpha (usesQ ? 1.0f : 0.45f);
        panel.slopeBox.setAlpha (usesSlope ? 1.0f : 0.45f);
        panel.slopeLab.setAlpha (usesSlope ? 1.0f : 0.45f);
        panel.gain.updateText();
        panel.q.updateText();
        if (slopePickerOpen && ! usesSlope)
            closeSlopePicker();
    }

    for (auto& button : panel.filterButtons)
    {
        const bool selected = int (button.shape) == shapeIdx;
        button.setToggleState (selected, juce::dontSendNotification);
        button.setColour (juce::TextButton::buttonColourId,
                          selected ? theme().accent : theme().wellBg);
        button.setColour (juce::TextButton::textColourOffId,
                          selected ? theme().onAccent : theme().textDim);
    }

    if (shapePickerOpen)
        syncShapePickerHighlight (shapeIdx, theme().accent);
    if (slopePickerOpen)
        syncSlopePickerHighlight (int (b.slopeDbPerOct), theme().accent);

    if (rewired || ! wasActive)
        panel.repaint();
}

juce::RangedAudioParameter* RookEQEditor::bandParam (int band, const char* suffix) const
{
    return processorRef.state().getParameter ("b" + juce::String (band + 1) + "_" + suffix);
}

void RookEQEditor::setBandParam (int band, const char* suffix, double value)
{
    if (auto* p = bandParam (band, suffix))
        p->setValueNotifyingHost (p->convertTo0to1 (float (value)));
}

void RookEQEditor::setBandParamAsGesture (int band, const char* suffix, double value)
{
    if (auto* p = bandParam (band, suffix))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (float (value)));
        p->endChangeGesture();
    }
}

void RookEQEditor::updateHandlePositions()
{
    const int mode = processorRef.editorView.load();

    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        auto& h = handles[size_t (i)];
        if (curveArea.isEmpty())
        {
            h.live = false;
            continue;
        }

        const rookeq::Band b = bandFromParams (i);
        h.live = b.enabled || bandHasSavedSettings (b, i);

        if (h.live)
        {
            const auto vis = rookeq::curve::bandModeVisibility (mode, int (b.placement));
            h.inView     = vis == rookeq::curve::ModeVisibility::active;
            h.modeHidden = vis == rookeq::curve::ModeVisibility::hidden;
            h.modelFreq = juce::jlimit (kMinF, kMaxF, b.frequencyHz);
            h.modelNodeDb = rookeq::curve::nodeDbFor (b);
            h.placement = b.placement;
            h.bandOn = b.enabled;
        }

        if (h.live || h.alpha > 0.0)
            h.pos = { float (fToX (h.modelFreq, curveArea, xWarp())),
                      float (dbToY (h.modelNodeDb, curveArea, displayRangeDb)) };
    }
}

void RookEQEditor::advanceHandleFades()
{
    for (auto& h : handles)
        h.alpha = fadeTick (h.alpha, (! curveArea.isEmpty() && h.live && ! h.modeHidden)
                                         ? ((h.inView && h.bandOn) ? 1.0 : kDimAlpha) : 0.0);
}

bool RookEQEditor::bandIsOn (int band) const
{
    const juce::String id = "b" + juce::String (band + 1) + "_on";
    if (auto* v = processorRef.state().getRawParameterValue (id))
        return v->load() > 0.5f;
    return false;
}

int RookEQEditor::freeBandSlot() const
{
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
        if (! bandIsOn (i) && ! bandHasSavedSettings (bandFromParams (i), i))
            return i;
    return -1;
}

rookeq::Band RookEQEditor::bandForClickAt (juce::Point<float> p, int slot) const
{
    double gainMin = -30.0, gainMax = 30.0;
    if (auto* prm = bandParam (slot, "gain"))
    {
        const auto& r = prm->getNormalisableRange();
        gainMin = double (r.start);
        gainMax = double (r.end);
    }

    rookeq::Band b = rookeq::curve::newBandAt (xToF (double (p.x), curveArea, xWarp()),
                                               double (p.y),
                                               double (curveArea.getY()),
                                               double (curveArea.getHeight()),
                                               displayRangeDb, gainMin, gainMax, axisBottomWeight());

    b.placement = static_cast<rookeq::Placement> (processorRef.editorView.load());
    return b;
}

void RookEQEditor::updateGhost()
{
    const auto fade = [this]
    {
        ghost.alpha = fadeTick (ghost.alpha, 0.0);
        if (ghost.alpha > 0.0 && ghost.slot >= 0 && ! curveArea.isEmpty())
        {
            ghost.design.build (ghost.band, displaySampleRate);
            ghost.pos = { float (fToX (ghost.band.frequencyHz, curveArea, xWarp())),
                          float (dbToY (rookeq::curve::nodeDbFor (ghost.band),
                                        curveArea, displayRangeDb)) };
        }
    };

    if (curveArea.isEmpty() || ! mouseOverCurve || drag.band >= 0)
        return fade();
    if (! curveArea.contains (lastMousePos.toInt()))
        return fade();
    if (bandAtPosition (lastMousePos) >= 0)
        return fade();
    if (! rookeq::curve::clickMayCreate (nearestHandleDistance (lastMousePos)))
        return fade();
    if (occludedByChrome (lastMousePos.toInt()))
        return fade();
    if (dynamicsTabOnScreen())
        return fade();

    const int slot = freeBandSlot();
    if (slot < 0)
        return fade();

    ghost.slot = slot;
    ghost.band = bandForClickAt (lastMousePos, slot);

    ghost.design.build (ghost.band, displaySampleRate);

    ghost.pos.x = float (fToX (ghost.band.frequencyHz, curveArea, xWarp()));

    if (ghost.band.shape != rookeq::Shape::bell)
        ghost.pos.y = juce::jlimit (float (curveArea.getY()), float (curveArea.getBottom()),
                                    lastMousePos.y);
    else
        ghost.pos.y = float (dbToY (rookeq::curve::nodeDbFor (ghost.band),
                                    curveArea, displayRangeDb));

    ghost.alpha = fadeTick (ghost.alpha, 1.0);
}

double RookEQEditor::ghostMagnitudeDb (double f) const
{
    if (ghost.alpha <= 0.0)
        return 0.0;

    const double w = 2.0 * juce::MathConstants<double>::pi * f / displaySampleRate;
    double db = 0.0;
    for (int k = 0; k < ghost.design.numSections; ++k)
        db += 20.0 * std::log10 (std::abs (ghost.design.sections[k].response (w)) + 1e-300);
    return db;
}

int RookEQEditor::chromeWantBand() const
{
    if (drag.band >= 0)
        return drag.band;
    if (tagInUse())
        return tag.shownBand;
    // Automation can hide a hovered band without moving the pointer.
    if (hoverBand >= 0 && handles[size_t (hoverBand)].live && handles[size_t (hoverBand)].inView)
        return hoverBand;
    if (! mouseOverCurve || curveArea.isEmpty())
        return -1;

    return bandAtPosition (lastMousePos, rookeq::curve::kChromeHoverPx);
}

double RookEQEditor::nearestHandleDistance (juce::Point<float> p) const
{
    double best = 1.0e9;
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        const auto& h = handles[size_t (i)];
        if (! h.live || ! h.inView)
            continue;
        best = juce::jmin (best, double (h.pos.getDistanceFrom (p)));
    }
    return best;
}

int RookEQEditor::bandAtPosition (juce::Point<float> p, double radius) const
{
    int best = -1;
    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        const auto& h = handles[size_t (i)];
        if (! h.live || ! h.inView)
            continue;
        const float d = h.pos.getDistanceFrom (p);
        if (d < radius)
        {
            radius = d;
            best = i;
        }
    }
    return best;
}

int RookEQEditor::bandForClickAtPosition (juce::Point<float> p) const
{
    const int nearest = bandAtPosition (p);
    if (nearest < 0)
        return -1;

    const float nearestDistance = handles[size_t (nearest)].pos.getDistanceFrom (p);
    const float candidateLimit = juce::jmin (kHandleHitRadius,
                                              nearestDistance + kOverlapCycleTolerance);
    auto isCandidate = [&] (int band)
    {
        const auto& handle = handles[size_t (band)];
        return handle.live && handle.inView
            && handle.pos.getDistanceFrom (p) <= candidateLimit;
    };

    if (selectedBand < 0 || ! isCandidate (selectedBand))
        return nearest;

    for (int step = 1; step < RookEQProcessor::numBands; ++step)
    {
        const int candidate = (selectedBand + step) % RookEQProcessor::numBands;
        if (isCandidate (candidate))
            return candidate;
    }
    return selectedBand;
}

const char* RookEQEditor::vertParamName (VertMode m) noexcept
{
    switch (m)
    {
        case VertMode::gain: return "gain";
        case VertMode::cutQ: return "q";
        default:             return nullptr;
    }
}

RookEQEditor::VertMode RookEQEditor::vertModeFor (const rookeq::Band& b) noexcept
{
    if (rookeq::curve::nodeVerticalWritesQ (b.shape))
        return VertMode::cutQ;
    return rookeq::shapeUsesGain (b.shape) ? VertMode::gain : VertMode::none;
}

void RookEQEditor::setVertGesture (VertMode m)
{
    if (m == drag.gestureMode || drag.band < 0)
        return;

    if (const char* was = vertParamName (drag.gestureMode))
        if (auto* p = bandParam (drag.band, was))
            p->endChangeGesture();

    drag.gestureMode = m;

    if (const char* now = vertParamName (m))
        if (auto* p = bandParam (drag.band, now))
            p->beginChangeGesture();
}

void RookEQEditor::beginCurveDrag (int band, juce::Point<float> grabPoint)
{
    if (drag.band >= 0)
        return;

    if (isShowing()) grabKeyboardFocus();
    selectedBand = hoverBand = band;
    lastMousePos = grabPoint;
    mouseOverCurve = true;
    processorRef.beginUndoableEdit ("Move band");
    const rookeq::Band b = bandFromParams (band);

    drag.band      = band;
    drag.shape     = b.shape;
    drag.vert      = vertModeFor (b);
    drag.grabFreq  = b.frequencyHz;
    drag.grabX     = grabPoint.x;
    drag.nodeDb    = rookeq::curve::nodeDbFor (b);
    drag.lastY     = grabPoint.y;
    drag.gestureMode = VertMode::none;

    chromeBand = band;
    refreshBandOverview();
    refreshPanel();
    refreshTag();
    curveStaticLayer.repaint();

    if (auto* p = bandParam (band, "freq"))
        p->beginChangeGesture();
    setVertGesture (drag.vert);
}

void RookEQEditor::endCurveDrag()
{
    if (drag.band < 0)
        return;

    if (auto* p = bandParam (drag.band, "freq"))
        p->endChangeGesture();
    // Automation may have changed the shape since the gesture began.
    setVertGesture (VertMode::none);

    drag.band = -1;
    processorRef.endUndoableEdit();
}

void RookEQEditor::writeBand (int band, const rookeq::Band& b)
{
    jassert (drag.band < 0);

    setBandParamAsGesture (band, "shape", double (int (b.shape)));
    setBandParamAsGesture (band, "freq",  b.frequencyHz);
    setBandParamAsGesture (band, "gain",  b.gainDb);
    setBandParamAsGesture (band, "q",     b.q);
    setBandParamAsGesture (band, "slope", b.slopeDbPerOct);
    setBandParamAsGesture (band, "place", double (int (b.placement)));
    setBandParamAsGesture (band, "on",    b.enabled ? 1.0 : 0.0);
}

void RookEQEditor::deleteBand (int band)
{
    if (band < 0 || band >= RookEQProcessor::numBands)
        return;

    if (drag.band == band)
        endCurveDrag();

    processorRef.beginUndoableEdit ("Delete band");
    resetBand (band);
    processorRef.endUndoableEdit();

    rebuildDisplayDesigns();
    updateHandlePositions();

    if (selectedBand == band)
        selectedBand = -1;
    if (hoverBand == band)
    {
        hoverBand = -1;
    }

    if (tag.shownBand == band)
    {
        tag.shownBand = -1;
        if (processorRef.auditionBand.load (std::memory_order_relaxed) == band)
            processorRef.auditionBand.store (-1, std::memory_order_relaxed);
    }
}

void RookEQEditor::resetBand (int band)
{
    for (const char* suffix : { "place", "shape", "freq", "gain", "q", "slope",
                                "dynthresh", "dynattack", "dynrelease",
                                "dynknee", "dynext", "dynon", "on" })
    {
        if (auto* p = bandParam (band, suffix))
        {
            const bool wrap = ! tagDrag.holds (band, suffix) && ! panelDrag.holds (band, suffix);
            if (wrap)
                p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            if (wrap)
                p->endChangeGesture();
        }
    }
}

bool RookEQEditor::bandHasSavedSettings (const rookeq::Band& b, int band) const
{
    auto differsFromDefault = [this, band] (const char* suffix, float current)
    {
        auto* p = bandParam (band, suffix);
        if (p == nullptr)
            return false;
        const float def = p->convertFrom0to1 (p->getDefaultValue());
        return std::abs (current - def) > 1.0e-4f;
    };
    return differsFromDefault ("freq", float (b.frequencyHz))
        || differsFromDefault ("gain", float (b.gainDb))
        || differsFromDefault ("q", float (b.q))
        || differsFromDefault ("shape", float (int (b.shape)))
        || (rookeq::shapeUsesSlope (b.shape)
            && differsFromDefault ("slope", float (b.slopeDbPerOct)))
        || differsFromDefault ("place", float (int (b.placement)))
        || differsFromDefault ("dynon", b.dynOn ? 1.0f : 0.0f)
        || differsFromDefault ("dynthresh", float (b.dynThresholdDb))
        || differsFromDefault ("dynattack", float (b.dynAttackMs))
        || differsFromDefault ("dynrelease", float (b.dynReleaseMs))
        || differsFromDefault ("dynext", b.dynExternalSidechain ? 1.0f : 0.0f);
}

void RookEQEditor::auditionPressed (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && tag.dynAuditionBtn.isEnabled() && tag.shownBand >= 0)
        processorRef.auditionBand.store (tag.shownBand, std::memory_order_relaxed);
}

void RookEQEditor::listenPressed (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown()) startBandListen (e.getScreenPosition().toFloat().x);
}

void RookEQEditor::startBandListen (float screenX)
{
    if (listenHeldBand >= 0 || ! tag.listenBtn.isEnabled() || tag.shownBand < 0)
        return;
    listenHeldBand = tag.shownBand;
    selectedBand = listenHeldBand;
    refreshBandOverview();
    refreshPanel();
    listenStartScreenX = screenX;
    listenStartX = fToX (bandFromParams (listenHeldBand).frequencyHz, curveArea, xWarp());
    listenPlacementBand = listenHeldBand;
    listenTagStartX = tag.getX();
    listenTagLockedY = tag.getY();
    if (auto* p = bandParam (listenHeldBand, "freq"))
        p->beginChangeGesture();
    processorRef.listenBand.store (listenHeldBand, std::memory_order_relaxed);
    tag.listenBtn.setToggleState (true, juce::dontSendNotification);
}

void RookEQEditor::listenDragged (const juce::MouseEvent& e)
{
    if (listenHeldBand < 0 || curveArea.isEmpty())
        return;
    // Use screen coordinates because the tag moves with the band.
    const double x = listenStartX
        + double (e.getScreenPosition().toFloat().x - listenStartScreenX) / interfaceScale();
    if (auto* p = bandParam (listenHeldBand, "freq"))
        p->setValueNotifyingHost (p->convertTo0to1 (float (xToF (x, curveArea, xWarp()))));
}

void RookEQEditor::listenReleased()
{
    processorRef.listenBand.store (-1, std::memory_order_relaxed);
    if (listenHeldBand >= 0)
        if (auto* p = bandParam (listenHeldBand, "freq"))
            p->endChangeGesture();
    listenHeldBand = -1;
    tag.listenBtn.setToggleState (false, juce::dontSendNotification);
}

void RookEQEditor::auditionReleased()
{
    processorRef.auditionBand.store (-1, std::memory_order_relaxed);
}

bool RookEQEditor::clearClippingAt (juce::Point<int> pos)
{
    if (meterPaintBounds (inMeterArea).contains (pos))
        inMeter.clipped[0] = inMeter.clipped[1] = false;
    else if (meterPaintBounds (outMeterArea).contains (pos))
        outMeter.clipped[0] = outMeter.clipped[1] = false;
    else
        return false;

    repaint();
    return true;
}

void RookEQEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto position = logicalPoint (e.position);
    const auto point = position.toInt();

    if (e.getNumberOfClicks() == 1)
        bandCreatedThisClick = -1;

    if (analyzerPanelWanted && ! analyzerPanelInUse())
    {
        analyzerPanelWanted = false;
        return;
    }

    if (shapePickerOpen)
    {
        closeShapePicker();
        return;
    }
    if (slopePickerOpen)
    {
        closeSlopePicker();
        return;
    }

    if (clearClippingAt (point) || ! curveArea.contains (point) || drag.band >= 0)
        return;

    if (e.mods.isPopupMenu())
    {
        if (const int band = bandAtPosition (position); band >= 0)
            deleteBand (band);
        else
            selectedBand = -1;
        return;
    }

    int band = e.getNumberOfClicks() == 1 ? bandForClickAtPosition (position)
                                          : bandAtPosition (position);
    if (e.getNumberOfClicks() != 1 && selectedBand >= 0)
    {
        const auto& selected = handles[size_t (selectedBand)];
        if (selected.live && selected.inView && selected.pos.getDistanceFrom (position) < kHandleHitRadius)
            band = selectedBand;
    }

    if (band >= 0)
    {
        selectedBand = band;
        if (e.getNumberOfClicks() == 2 && band != bandCreatedThisClick
            && vertModeFor (bandFromParams (band)) == VertMode::gain)
            setBandParamAsGesture (band, "gain", 0.0);
        else
            beginCurveDrag (band, position);
        return;
    }

    if (occludedByChrome (point))
        return;
    if (dynamicsTabOnScreen())
    {
        tag.dynExpanded = false;
        selectedBand = -1;
        return;
    }
    if (! rookeq::curve::clickMayCreate (nearestHandleDistance (position)))
        return;

    if (const int slot = freeBandSlot(); slot >= 0)
    {
        const rookeq::Band created = bandForClickAt (position, slot);
        processorRef.beginUndoableEdit ("Create band");
        creationUndoOpen = true;
        writeBand (slot, created);

        rebuildDisplayDesigns();
        updateHandlePositions();
        handles[size_t (slot)].alpha =
            std::max (handles[size_t (slot)].alpha, kFadeInStep);

        selectedBand = slot;
        bandCreatedThisClick = slot;
        beginCurveDrag (slot, position);

        ghost.alpha = 0.0;
        curveStaticLayer.repaint();
    }
    else
    {
        selectedBand = -1;
    }
}

void RookEQEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto position = logicalPoint (e.position);
    lastMousePos = position;
    mouseOverCurve = curveArea.contains (position.toInt());

    if (drag.band < 0)
        return;

    const double x = fToX (drag.grabFreq, curveArea, xWarp()) + double (position.x - drag.grabX);
    setBandParam (drag.band, "freq", juce::jlimit (kMinF, kMaxF, xToF (x, curveArea, xWarp())));

    if (drag.vert == VertMode::none)
        return;

    // Apply each delta at the current scale so a range change cannot jump the node.
    drag.nodeDb += yToDb (position.y, curveArea, displayRangeDb)
                 - yToDb (drag.lastY,   curveArea, displayRangeDb);
    drag.lastY = position.y;

    const rookeq::Band b = bandFromParams (drag.band);

    if (b.shape != drag.shape)
    {
        drag.shape  = b.shape;
        drag.vert   = vertModeFor (b);
        drag.nodeDb = rookeq::curve::nodeDbFor (b);
        setVertGesture (drag.vert);
        if (drag.vert == VertMode::none)
            return;
    }

    if (drag.vert == VertMode::cutQ)
    {
        if (auto* p = bandParam (drag.band, "q"))
        {
            const auto& r = p->getNormalisableRange();
            drag.nodeDb = juce::jlimit (rookeq::curve::cutQToCornerDb (double (r.start)),
                                        rookeq::curve::cutQToCornerDb (double (r.end)),
                                        drag.nodeDb);
            setBandParam (drag.band, "q", rookeq::curve::cutCornerDbToQ (drag.nodeDb));
        }
        return;
    }

    const double k = rookeq::curve::nodeGainScale (b.shape);
    if (auto* p = bandParam (drag.band, "gain"); p != nullptr && k > 0.0)
    {
        const auto& r = p->getNormalisableRange();
        drag.nodeDb = juce::jlimit (double (r.start) / k, double (r.end) / k, drag.nodeDb);
        setBandParam (drag.band, "gain",
                      rookeq::curve::nodeDbToGainDb (b.shape, drag.nodeDb));
    }
}

void RookEQEditor::mouseUp (const juce::MouseEvent& e)
{
    endCurveDrag();
    if (creationUndoOpen)
    {
        processorRef.endUndoableEdit();
        creationUndoOpen = false;
    }

    const auto position = logicalPoint (e.position);
    lastMousePos = position;
    mouseOverCurve = curveArea.contains (position.toInt());
    const int band = mouseOverCurve ? bandAtPosition (position) : -1;
    if (band != hoverBand)
    {
        hoverBand = band;
        curveStaticLayer.repaint();
    }
}

void RookEQEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto position = logicalPoint (e.position);
    lastMousePos = position;
    mouseOverCurve = curveArea.contains (position.toInt());

    const int band = mouseOverCurve ? bandAtPosition (position) : -1;
    if (band != hoverBand)
    {
        hoverBand = band;
        setMouseCursor (band < 0 ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
        curveStaticLayer.repaint();
    }
}

void RookEQEditor::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (hoverBand < 0)
        return;

    // Automation can hide a band without moving the parked pointer.
    if (! handles[size_t (hoverBand)].live || ! handles[size_t (hoverBand)].inView)
        return;

    if (wheel.deltaY == 0.0f || std::abs (wheel.deltaY) <= std::abs (wheel.deltaX))
        return;

    const rookeq::Band b = bandFromParams (hoverBand);
    const bool up = wheel.deltaY > 0.0f;

    if (! rookeq::curve::wheelMovesQ (b.shape))
    {
        const double step = up ? 6.0 : -6.0;
        const double next = juce::jlimit (6.0, 96.0, double (b.slopeDbPerOct) + step);
        setBandParamAsGesture (hoverBand, "slope", next);
        return;
    }

    if (auto* p = bandParam (hoverBand, "q"))
    {
        const double next = rookeq::curve::wheelNudgeNormalised (double (p->getValue()), up);
        p->beginChangeGesture();
        p->setValueNotifyingHost (float (next));
        p->endChangeGesture();
    }
}

void RookEQEditor::mouseExit (const juce::MouseEvent&)
{
    mouseOverCurve = false;

    if (hoverBand >= 0)
    {
        hoverBand = -1;
        curveStaticLayer.repaint();
    }
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

void RookEQEditor::drawGhost (juce::Graphics& g, juce::Rectangle<int> a) const
{
    if (ghost.alpha <= 0.0 || ghost.slot < 0)
        return;

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (a);

    const float fade = float (ghost.alpha);
    const auto colour = theme().placement[size_t (ghost.band.placement)];

    const double fEnd = juce::jmin (kMaxF, 0.5 * displaySampleRate);
    juce::Path path;
    const int n = juce::jmax (2, a.getWidth());
    for (int i = 0; i < n; ++i)
    {
        const double t = double (i) / double (n - 1);
        const float x = float (a.getX() + t * a.getWidth());
        const double f = xToF (double (x), a, xWarp());
        if (f > fEnd)
            break;
        const double db = juce::jlimit (-displayRangeDb, displayRangeDb,
                                        displayMagnitudeDb (f, processorRef.editorView.load())
                                            + ghostMagnitudeDb (f));
        const float y = float (dbToY (db, a, displayRangeDb));
        if (i == 0) path.startNewSubPath (x, y);
        else        path.lineTo (x, y);
    }

    const juce::Point<float> h = ghost.pos;

    const juce::Point<float> fadeCentre (h.x, float (dbToY (rookeq::curve::nodeDbFor (ghost.band),
                                                            a, displayRangeDb)));
    constexpr float kGhostFadeStartPx = 70.0f, kGhostFadeEndPx = 140.0f;
    const double fadePlateau = double (kGhostFadeStartPx / kGhostFadeEndPx);

    auto fadedRadial = [&] (juce::Colour c)
    {
        juce::ColourGradient grad (c, fadeCentre.x, fadeCentre.y, c.withAlpha (0.0f),
                                   fadeCentre.x + kGhostFadeEndPx, fadeCentre.y, true);
        grad.addColour (fadePlateau, c);
        return grad;
    };

    g.setGradientFill (fadedRadial (juce::Colours::black.withAlpha (0.30f * fade)));
    g.strokePath (path, juce::PathStrokeType (3.0f));

    g.setGradientFill (fadedRadial (colour.withAlpha (0.22f * fade)));
    g.strokePath (path, juce::PathStrokeType (2.0f));

    const float r = kHandleRadius;
    g.setColour (juce::Colours::black.withAlpha (0.45f * fade));
    g.fillEllipse (h.x - r, h.y - r, 2.0f * r, 2.0f * r);
    g.setColour (colour.withAlpha (0.85f * fade));
    g.drawEllipse (h.x - r, h.y - r, 2.0f * r, 2.0f * r, 1.5f);
    g.setColour (colour.withAlpha (0.85f * fade));
    g.setFont (rookeq::displayFont (float (int (r * 1.4f))));
    g.drawText (juce::String (ghost.slot + 1),
                juce::Rectangle<float> (h.x - r, h.y - r, 2.0f * r, 2.0f * r),
                juce::Justification::centred, false);

    const auto glyphBox = drawShapeGlyph (g, a, ghost.band.shape, h, colour, fade);

    drawFreqGainReadout (g, a, glyphBox.getCentreX(), glyphBox.getY(), glyphBox.getBottom(),
                        ghost.band.frequencyHz, rookeq::shapeUsesGain (ghost.band.shape),
                        ghost.band.gainDb, colour, fade);
}

void RookEQEditor::drawFreqGainReadout (juce::Graphics& g, juce::Rectangle<int> a,
                                        float midX, float topY, float bottomY,
                                        double frequencyHz, bool hasGain, double gainDb,
                                        juce::Colour colour, float fade, bool stackAboveAnchor) const
{
    constexpr float kReadoutW = 110.0f, kReadoutH = 14.0f, kReadoutGap = 2.0f;
    const float readoutX = midX - 0.5f * kReadoutW;

    g.setColour (colour.withAlpha (0.75f * fade));
    g.setFont (rookeq::numericFont (11.0f));

    const juce::String freqText = juce::String (rookeq::format::frequency (frequencyHz)) + " Hz";

    juce::String dbText;
    if (hasGain)
        dbText << (gainDb >= 0.0 ? "+" : "") << rookeq::format::decibels (gainDb) << " dB";

    if (stackAboveAnchor)
    {
        const float dbY   = juce::jmax (float (a.getY()), topY - kReadoutGap - kReadoutH);
        const float freqY = hasGain ? juce::jmax (float (a.getY()), dbY - kReadoutGap - kReadoutH)
                                    : dbY;
        g.drawText (freqText, juce::Rectangle<float> (readoutX, freqY, kReadoutW, kReadoutH),
                    juce::Justification::centred, false);
        if (hasGain)
            g.drawText (dbText, juce::Rectangle<float> (readoutX, dbY, kReadoutW, kReadoutH),
                        juce::Justification::centred, false);
        return;
    }

    const float freqY = juce::jmax (float (a.getY()), topY - kReadoutGap - kReadoutH);
    g.drawText (freqText, juce::Rectangle<float> (readoutX, freqY, kReadoutW, kReadoutH),
                juce::Justification::centred, false);

    if (hasGain)
    {
        const float dbY = juce::jmin (float (a.getBottom()) - kReadoutH, bottomY + kReadoutGap);
        g.drawText (dbText, juce::Rectangle<float> (readoutX, dbY, kReadoutW, kReadoutH),
                    juce::Justification::centred, false);
    }
}

juce::Rectangle<float> RookEQEditor::drawShapeGlyph (juce::Graphics& g, juce::Rectangle<int> a,
                                                      rookeq::Shape shape, juce::Point<float> node,
                                                      juce::Colour colour, float fade) const
{
    constexpr float kGlyphW = 46.0f, kGlyphH = 26.0f, kGlyphGap = 6.0f, kPad = 3.0f;

    const double reach = double (kHandleRadius + kGlyphGap + kGlyphW);
    const int side = rookeq::curve::glyphSide (double (node.x), reach,
                                               double (a.getX()), double (a.getWidth()));

    const float boxX = side > 0 ? node.x + kHandleRadius + kGlyphGap
                                : node.x - kHandleRadius - kGlyphGap - kGlyphW;

    const float boxY = juce::jlimit (float (a.getY()),
                                     float (a.getBottom()) - kGlyphH,
                                     node.y - 0.5f * kGlyphH);
    const juce::Rectangle<float> box (boxX, boxY, kGlyphW, kGlyphH);

    rookeq::BandDesign d;
    d.build (rookeq::curve::glyphBandFor (shape), displaySampleRate);

    const int n = int (kGlyphW - 2.0f * kPad);
    std::vector<float> db (size_t (juce::jmax (2, n)), 0.0f);
    float lo = 1e30f, hi = -1e30f;
    for (int i = 0; i < int (db.size()); ++i)
    {
        const double t = double (i) / double (db.size() - 1);
        const double oct = (t * 2.0 - 1.0) * rookeq::curve::kGlyphOctaves;
        const double f = 1000.0 * std::pow (2.0, oct);
        const double w = 2.0 * juce::MathConstants<double>::pi * f / displaySampleRate;
        double v = 0.0;
        for (int k = 0; k < d.numSections; ++k)
            v += 20.0 * std::log10 (std::abs (d.sections[k].response (w)) + 1e-300);
        v = juce::jlimit (-rookeq::curve::kGlyphRangeDb, rookeq::curve::kGlyphRangeDb, v);
        db[size_t (i)] = float (v);
        lo = juce::jmin (lo, db[size_t (i)]);
        hi = juce::jmax (hi, db[size_t (i)]);
    }
    {
        const auto r = rookeq::curve::glyphRangeFor (double (lo), double (hi));
        lo = float (r.lo);
        hi = float (r.hi);
    }
    const float span = juce::jmax (1.0e-6f, hi - lo);

    auto yFor = [&] (float value)
    {
        return box.getY() + kPad + (1.0f - (value - lo) / span) * (kGlyphH - 2.0f * kPad);
    };

    juce::Path p;
    for (int i = 0; i < int (db.size()); ++i)
    {
        const float x = box.getX() + kPad
                      + (kGlyphW - 2.0f * kPad) * float (i) / float (db.size() - 1);
        const float y = yFor (db[size_t (i)]);
        if (i == 0) p.startNewSubPath (x, y);
        else        p.lineTo (x, y);
    }
    g.setColour (colour.withAlpha (0.95f * fade));
    g.strokePath (p, juce::PathStrokeType (1.6f));

    return box;
}

void RookEQEditor::drawListenRange (juce::Graphics& g, juce::Rectangle<int> a) const
{
    if (listenAlpha <= 0.0 || listenShownBand < 0 || a.isEmpty())
        return;

    const rookeq::Band b = bandFromParams (listenShownBand);
    rookeq::BandDesign d;
    if (! rookeq::buildListenDesign (b, displaySampleRate, d))
        return;
    double loHz = -1.0, hiHz = -1.0;
    rookeq::listenEdgesHz (d, b.frequencyHz, displaySampleRate, loHz, hiHz);

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (a);

    const float alpha = float (listenAlpha);
    const float dim = 0.18f * alpha, edgeDim = dim + 0.28f * alpha;
    constexpr float kShadowPx = 14.0f, kLineReachPx = 120.0f;
    const auto area = a.toFloat();
    const float handleY = handles[size_t (listenShownBand)].pos.y;
    const auto lineColour = theme().text;

    auto edgeLine = [&] (float x)
    {
        juce::ColourGradient grad (lineColour.withAlpha (0.0f), x, handleY - kLineReachPx,
                                   lineColour.withAlpha (0.0f), x, handleY + kLineReachPx, false);
        grad.addColour (0.5, lineColour.withAlpha (0.7f * alpha));
        g.setGradientFill (grad);
        g.fillRect (juce::Rectangle<float> (x - 0.5f, area.getY(), 1.0f, area.getHeight()));
    };

    {
        const int group = processorRef.editorView.load();
        constexpr float kGhostFadePx = 90.0f;
        constexpr int kFadeSteps = 8;
        const float loX = loHz > 0.0 ? float (fToX (loHz, a, xWarp())) : float (a.getX());
        const float hiX = hiHz > 0.0 ? float (fToX (hiHz, a, xWarp())) : float (a.getRight());

        const auto& freqs = pixelFreqs (a);
        std::array<juce::Path, kFadeSteps> runs;
        std::array<bool, kFadeSteps> open {};
        float prevX = 0.0f, prevY = 0.0f;
        int prevStep = -1;

        for (int px = 0; px <= a.getWidth(); ++px)
        {
            const float x = float (a.getX() + px);
            const float past = juce::jmax (loX - x, x - hiX);
            const float reach = past <= 0.0f ? 1.0f : 1.0f - past / kGhostFadePx;
            const int step = reach <= 0.0f ? -1
                                           : juce::jlimit (0, kFadeSteps - 1,
                                                           int (reach * float (kFadeSteps)) );
            const double f = freqs[size_t (px)];
            const rookeq::ResponseTrig t (2.0 * juce::MathConstants<double>::pi * f / displaySampleRate);
            double mag = rookeq::magnitudeSquared (d, t);
            for (const auto& bd : liveDisplayDesigns)
                if (int (bd.placement) == group)
                    mag *= rookeq::magnitudeSquared (bd, t);
            const double db = rookeq::magnitudeToDb (mag);

            if (step < 0 || db < -displayRangeDb * 1.1)
            {
                prevStep = -1;
                continue;
            }

            const float y = float (dbToY (juce::jmin (db, displayRangeDb), a, displayRangeDb));
            if (prevStep >= 0)
            {
                auto& run = runs[size_t (step)];
                if (! open[size_t (step)] || step != prevStep)
                {
                    run.startNewSubPath (prevX, prevY);
                    open[size_t (step)] = true;
                }
                run.lineTo (x, y);
            }
            prevX = x; prevY = y; prevStep = step;
        }

        const juce::PathStrokeType ghostStroke (1.4f, juce::PathStrokeType::curved,
                                                juce::PathStrokeType::rounded);
        for (int i = 0; i < kFadeSteps; ++i)
            if (open[size_t (i)])
            {
                const float reach = (float (i) + 0.5f) / float (kFadeSteps);
                g.setColour (lineColour.withAlpha (0.55f * alpha * reach));
                g.strokePath (runs[size_t (i)], ghostStroke);
            }
    }

    if (loHz > 0.0)
    {
        const float x = float (fToX (loHz, a, xWarp()));
        g.setColour (juce::Colours::black.withAlpha (dim));
        g.fillRect (area.withRight (juce::jmax (area.getX(), x - kShadowPx)));
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (dim), x - kShadowPx, 0.0f,
                                                 juce::Colours::black.withAlpha (edgeDim), x, 0.0f, false));
        g.fillRect (juce::Rectangle<float> (x - kShadowPx, area.getY(), kShadowPx, area.getHeight()));
        edgeLine (x);
    }
    if (hiHz > 0.0)
    {
        const float x = float (fToX (hiHz, a, xWarp()));
        g.setColour (juce::Colours::black.withAlpha (dim));
        g.fillRect (area.withLeft (juce::jmin (area.getRight(), x + kShadowPx)));
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (edgeDim), x, 0.0f,
                                                 juce::Colours::black.withAlpha (dim), x + kShadowPx, 0.0f, false));
        g.fillRect (juce::Rectangle<float> (x, area.getY(), kShadowPx, area.getHeight()));
        edgeLine (x);
    }
}

juce::Rectangle<float> RookEQEditor::cutFrequencyReadoutBounds (int band, juce::Rectangle<int> a) const
{
    const auto node = handles[size_t (band)].pos;
    const float anchorY = juce::jmin (node.y, float (dbToY (0.0, a, displayRangeDb)));
    const float x = juce::jlimit (float (a.getX()), float (a.getRight()) - 110.0f, node.x - 55.0f);
    const float y = juce::jmax (float (a.getY()), anchorY - kHandleRadius - 1.5f - 2.0f - 14.0f);
    return { x, y, 110.0f, 14.0f };
}

void RookEQEditor::drawHandles (juce::Graphics& g, juce::Rectangle<int> a) const
{
    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (a);

    for (int i = 0; i < RookEQProcessor::numBands; ++i)
    {
        const auto& info = handles[size_t (i)];
        if (info.alpha <= 0.0)
            continue;

        const juce::Point<float> h = info.pos;

        if (! a.toFloat().expanded (kHandleRadius * 2.0f).contains (h))
            continue;

        const float alpha = float (info.alpha);

        const auto colour = (i == selectedBand ? theme().accent
                              : theme().placement[size_t (info.placement)]).withMultipliedAlpha (alpha);
        const bool hot = info.live && info.inView
                      && ((i == hoverBand) || (i == drag.band) || (i == selectedBand));
        const float r = hot ? kHandleRadius + 1.5f : 7.0f;

        g.setColour (juce::Colours::black.withAlpha (0.55f * alpha));
        g.fillEllipse (h.x - r - 1.5f, h.y - r - 1.5f, 2.0f * (r + 1.5f), 2.0f * (r + 1.5f));

        g.setColour (colour.withMultipliedAlpha (hot ? 1.0f : 0.85f));
        g.fillEllipse (h.x - r, h.y - r, 2.0f * r, 2.0f * r);

        if (hot)
        {
            g.setColour (juce::Colours::white.withAlpha (0.9f * alpha));
            g.drawEllipse (h.x - r, h.y - r, 2.0f * r, 2.0f * r, 1.5f);
        }
        else
        {
            g.setColour (theme().text.withAlpha (0.8f * alpha));
            g.drawEllipse (h.x - r, h.y - r, 2.0f * r, 2.0f * r, 1.1f);
        }

        g.setColour (colour.contrasting().withAlpha (0.95f * alpha));
        g.setFont (rookeq::displayFont (float (rookeq::curve::bandNumberFontPx (i + 1))));
        g.drawText (juce::String (i + 1),
                    juce::Rectangle<float> (h.x - r, h.y - r, 2.0f * r, 2.0f * r),
                    juce::Justification::centred, false);

        const auto b = bandFromParams (i);
        const auto arrow = rookeq::curve::dynRangeArrowFor (b.dynOn, b.gainDb);
        if (arrow != rookeq::curve::DynRangeArrow::none)
        {
            constexpr float kArrowW = 5.0f, kArrowH = 4.0f, kArrowGap = 2.0f;
            const float cx = h.x;
            const bool up = arrow == rookeq::curve::DynRangeArrow::up;
            const float tipY = up ? h.y - r - kArrowGap - kArrowH : h.y + r + kArrowGap + kArrowH;
            const float baseY = up ? tipY + kArrowH : tipY - kArrowH;
            juce::Path tri;
            tri.startNewSubPath (cx - 0.5f * kArrowW, baseY);
            tri.lineTo (cx + 0.5f * kArrowW, baseY);
            tri.lineTo (cx, tipY);
            tri.closeSubPath();
            g.setColour (colour.withMultipliedAlpha (0.9f));
            g.fillPath (tri);
        }

        if (drag.band == i)
        {
            const auto plainColour = theme().placement[size_t (info.placement)];
            if (rookeq::shapeUsesSlope (b.shape))
            {
                g.setColour (plainColour.withAlpha (0.75f * alpha));
                g.setFont (rookeq::numericFont (11.0f));
                g.drawText (juce::String (rookeq::format::frequency (b.frequencyHz)) + " Hz",
                            cutFrequencyReadoutBounds (i, a), juce::Justification::centred, false);
            }
            else
                drawFreqGainReadout (g, a, h.x, h.y - r, h.y + r,
                                    b.frequencyHz, rookeq::shapeUsesGain (b.shape), b.gainDb,
                                    plainColour, alpha, true);
        }
    }
}

void RookEQEditor::updateDisplayRange()
{
    rangeStep = juce::jlimit (0, kNumManualRanges - 1, rangeBox.getSelectedItemIndex());
    const double target = kManualRangeLadder[rangeStep];
    displayRangeDb += (target - displayRangeDb) * kRangeGlideAlpha;
    if (std::abs (target - displayRangeDb) < 0.01)
        displayRangeDb = target;
}

void RookEQEditor::drawGrid (juce::Graphics& g, juce::Rectangle<int> a)
{
    const auto& th = theme();
    for (int decade : { 10, 100, 1000, 10000 })
        for (int multiple = 1; multiple <= 9; ++multiple)
        {
            const double frequency = double (decade * multiple);
            if (frequency < 20 || frequency > 20000) continue;
            g.setColour (th.gridFreq.withMultipliedAlpha (multiple == 1 || multiple == 2 || multiple == 5 ? 1.0f : 0.6f));
            g.drawVerticalLine (int (fToX (frequency, a, xWarp())), float (a.getY()), float (a.getBottom()));
        }
    const double step = gridStepDb (displayRangeDb);
    for (double db = -displayRangeDb; db <= displayRangeDb + 0.01; db += step)
    {
        const int y = int (dbToY (db, a, displayRangeDb));
        g.setColour (std::abs (db) < 0.01 ? th.gridStrong : th.gridFaint);
        g.drawHorizontalLine (y, float (a.getX()), float (a.getRight()));
        g.setColour (th.gridLabel);
        g.setFont (rookeq::bodyFont (12.5f));
        g.drawText ((db > 0 ? "+" : "") + juce::String (db, 0), a.getX() - 38, y - 8, 26, 16,
                    juce::Justification::centredRight);
    }
    const std::pair<double, const char*> labels[] = {
        {20,"20"},{50,"50"},{100,"100"},{200,"200"},{500,"500"},
        {1000,"1k"},{2000,"2k"},{5000,"5k"},{10000,"10k"},{20000,"20k"}
    };
    g.setFont (rookeq::bodyFont (12.5f));
    for (const auto& item : labels)
        g.drawText (item.second, item.first == 20000 ? a.getRight() - 48 : int (fToX (item.first, a, xWarp())) - 18,
                    a.getBottom() + 9, 36, 18,
                    juce::Justification::centred);
}

void RookEQEditor::drawCurve (juce::Graphics& g, juce::Rectangle<int> a)
{
    const double nyquist = 0.5 * displaySampleRate;
    const double fEnd = juce::jmin (kMaxF, nyquist);
    const int n = juce::jmax (2, a.getWidth() + 1);

    if (fEnd < kMaxF)
    {
        auto beyond = a.withLeft (int (fToX (fEnd, a, xWarp()))).toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (beyond);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawVerticalLine (int (beyond.getX()), float (a.getY()), float (a.getBottom()));
    }

    const auto drawSelectedBand = [&]
    {
        if (selectedBand >= 0)
        {
            const auto& sel = handles[size_t (selectedBand)];
            if (sel.live && sel.inView && sel.alpha > 0.0)
            {
                juce::Path bandLine;
                float bandLastX = float (a.getX());
                for (int i = 0; i < n; ++i)
                {
                    const double t = double (i) / double (n - 1);
                    const float x = float (a.getX() + t * a.getWidth());
                    const double f = xToF (double (x), a, xWarp());
                    if (f > fEnd)
                        break;
                    const double db = juce::jlimit (-displayRangeDb, displayRangeDb,
                                                    bandMagnitudeDb (f, selectedBand));
                    const float y = float (dbToY (db, a, displayRangeDb));
                    if (i == 0) bandLine.startNewSubPath (x, y);
                    else        bandLine.lineTo (x, y);
                    bandLastX = x;
                }

                juce::Path bandFill (bandLine);
                const float zeroY = float (dbToY (0.0, a, displayRangeDb));
                bandFill.lineTo (bandLastX, zeroY);
                bandFill.lineTo (float (a.getX()), zeroY);
                bandFill.closeSubPath();

                const auto selectedColour = theme().accent;
                const float selectionAlpha = float (sel.alpha);

                g.setGradientFill (juce::ColourGradient (selectedColour.withAlpha (selectionAlpha * 0.25f), sel.pos,
                                                              selectedColour.withAlpha (0.03f), { sel.pos.x, zeroY }, false));
                g.fillPath (bandFill);
                g.setGradientFill (juce::ColourGradient (selectedColour.withAlpha (selectionAlpha), sel.pos,
                                                              selectedColour.withAlpha (0.0f), sel.pos.translated (170, 0), true));
                g.strokePath (bandLine, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved,
                                                               juce::PathStrokeType::rounded));
            }
        }
    };

    auto drawGroup = [&] (int placementGroup, juce::Colour curveColour,
                          float fillAlpha, float strokeAlpha, float strokeWidth)
    {
        juce::Path path;
        const auto& freqs = pixelFreqs (a);
        float lastX = float (a.getX());
        for (int i = 0; i < n; ++i)
        {
            const float x = float (a.getX() + i);
            const double f = freqs[size_t (juce::jmin (i, int (freqs.size()) - 1))];
            if (f > fEnd)
                break;
            const double db = juce::jlimit (-displayRangeDb, displayRangeDb,
                                            displayMagnitudeDb (f, placementGroup));
            const float y = float (dbToY (db, a, displayRangeDb));
            if (i == 0) path.startNewSubPath (x, y);
            else        path.lineTo (x, y);
            lastX = x;
        }

        if (fillAlpha > 0.0f)
        {
            juce::Path fill (path);
            fill.lineTo (lastX, float (dbToY (0.0, a, displayRangeDb)));
            fill.lineTo (float (a.getX()), float (dbToY (0.0, a, displayRangeDb)));
            fill.closeSubPath();
            g.setColour (curveColour.withAlpha (fillAlpha));
            g.fillPath (fill);
        }

        g.setColour (curveColour.withAlpha (strokeAlpha));
        g.strokePath (path, juce::PathStrokeType (strokeWidth));
    };

    const int activeMode = processorRef.editorView.load();

    int order[3];
    rookeq::curve::curveDrawOrder (activeMode, order);
    for (int group : order)
    {
        switch (rookeq::curve::curveTierFor (activeMode, group))
        {
            case rookeq::curve::CurveTier::active:
                drawGroup (group, theme().text, 0.0f, 0.9f, 1.25f);
                break;
            case rookeq::curve::CurveTier::medium:
                drawGroup (group, theme().placement[size_t (group)], 0.0f,
                           float (kDimAlpha), 1.2f);
                break;
            case rookeq::curve::CurveTier::dark:
                drawGroup (group, theme().placement[size_t (group)], 0.0f,
                           kCurveDarkAlpha, 1.2f);
                break;
        }
    }

    drawSelectedBand();

    if (anyLiveDynamicsActive)
    {
        juce::Path livePath;
        for (int i = 0; i < n; ++i)
        {
            const double t = double (i) / double (n - 1);
            const float x = float (a.getX() + t * a.getWidth());
            const double f = xToF (double (x), a, xWarp());
            if (f > fEnd)
                break;
            const double db = juce::jlimit (-displayRangeDb, displayRangeDb,
                                            liveDisplayMagnitudeDb (f, activeMode));
            const float y = float (dbToY (db, a, displayRangeDb));
            if (i == 0) livePath.startNewSubPath (x, y);
            else        livePath.lineTo (x, y);
        }
        g.setColour (theme().liveDynamics.withAlpha (0.9f));
        g.strokePath (livePath, juce::PathStrokeType (1.5f));
    }

    if (fEnd < kMaxF)
    {
        g.setColour (theme().textDim);
        g.setFont (rookeq::bodyFont (11.0f));
        g.drawText ("Nyquist " + juce::String (rookeq::format::frequency (nyquist)) + " Hz",
                    int (fToX (fEnd, a, xWarp())) - 154, a.getY() + 24, 148, 16,
                    juce::Justification::centredRight, false);
    }
    if (selectedBand >= 0)
    {
        const auto& sel = handles[size_t (selectedBand)];
        const double frequencyLimit = 0.49 * displaySampleRate;
        if (sel.live && sel.inView && sel.alpha > 0.0 && sel.modelFreq > frequencyLimit)
        {
            g.setColour (theme().text);
            g.setFont (rookeq::bodyFont (12.0f));
            const auto notice = "Band " + juce::String (selectedBand + 1) + ": "
                + juce::String (rookeq::format::frequency (sel.modelFreq)) + " Hz requested, limited to "
                + juce::String (rookeq::format::frequency (frequencyLimit)) + " Hz";
            g.drawText (notice, a.getX() + 8, a.getY() + 4, juce::jmin (580, a.getWidth() - 16), 16,
                        juce::Justification::centredLeft, false);
        }
    }
}

void RookEQEditor::paintConsole (juce::Graphics& g)
{
    const auto bounds = logicalBounds();
    g.drawImageAt (consoleChassis, 0, 0);
    const int w = bounds.getWidth(), consoleY = dashArea.getY();
    const auto seam = [&] (int y)
    {
        g.setColour (juce::Colour (0xff070a0d));
        g.fillRect (0, y - 2, w, 2);
        g.setColour (juce::Colour (0xff60666c));
        g.fillRect (0, y, w, 1);
        g.setColour (juce::Colour (0xff282e33));
        g.fillRect (0, y + 1, w, 1);
    };
    seam (62);
    seam (consoleY);
    g.setColour (juce::Colour (0xff30363b));
    g.drawHorizontalLine (bounds.getBottom() - 7, 0, float (w));
    for (const int x : { 101, w - 101 })
    {
        g.setColour (juce::Colour (0xff05080a));
        g.fillRect (x - 1, 64, 3, consoleY - 65);
        g.setColour (juce::Colour (0xff697077));
        g.drawVerticalLine (x + 1, 64, float (consoleY - 1));
    }
    for (const int x : { 14, w - 89 })
        rookeq::gauge::well (g, { float (x), 75, 75, float (consoleY - 91) }, theme());

    const auto crestTransform = juce::RectanglePlacement (juce::RectanglePlacement::centred)
                                    .getTransformToFit (crestPath.getBounds(), { 29, 14, 25, 34 });
    g.setColour (juce::Colour (rookeq::kBrandRedArgb));
    g.fillPath (crestPath, crestTransform);
    g.setFont (rookeq::displayFont (32.0f));
    g.setColour (juce::Colour (0xffd9dce0));
    g.drawText ("ROOK", 80, 16, 97, 30, juce::Justification::centredLeft);
    g.setColour (theme().accent);
    g.drawText ("EQ", 174, 16, 55, 30, juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff8d9298));
    g.setFont (rookeq::bodyFont (10.0f).withExtraKerningFactor (0.4f));
    if (! taglineArea.isEmpty())
        g.drawFittedText ("SOUND WITH\nINTENTION", taglineArea, juce::Justification::centredRight, 2);
    g.setColour (juce::Colour (0xffb4bac0));
    g.setFont (rookeq::bodyFont (12.0f));
    g.drawText ("v" JucePlugin_VersionString, 80, 44, 155, 15, juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff252b30));
    g.drawRect (curveArea, 1);
    g.setFont (rookeq::bodyFont (13.0f));
    g.setColour (theme().textDim);
    g.drawText ("dB", curveArea.getX() - 30, curveArea.getY() + 8, 24, 16, juce::Justification::centredLeft);
    g.drawText ("Hz", curveArea.getRight() - 21, curveArea.getBottom() + 9, 21, 18, juce::Justification::centredRight);
    drawMeter (g, inMeterArea, inMeter);
    drawMeter (g, outMeterArea, outMeter);
}

void RookEQEditor::layoutConsole()
{
    const auto bounds = logicalBounds();
    const int w = bounds.getWidth(), h = bounds.getHeight();
    const int dashTop = h - rookeq::gauge::kDashboardHeight;
    headerArea = bounds.withHeight (63);
    dashArea = bounds.withTop (dashTop);
    if (consoleChassis.getWidth() != w || consoleChassis.getHeight() != h || chassisThemeId != editorThemeId)
    {
        consoleChassis = rookeq::gauge::chassis (w, h, theme());
        chassisThemeId = editorThemeId;
    }
    brandBadgeArea = { 29, 14, 210, 34 };
    themeBox.setBounds ({}); scaleBox.setBounds ({});
    const int left = (w - 432) / 2;
    previousPresetButton.setBounds (left, 16, 31, 30);
    presetBtn.setBounds (left + 31, 16, 189, 30);
    nextPresetButton.setBounds (left + 220, 16, 32, 30);
    undoButton.setBounds (left + 267, 18, 30, 26);
    redoButton.setBounds (left + 297, 18, 30, 26);
    comparisonAButton.setBounds (left + 342, 16, 30, 30);
    copyComparisonButton.setBounds (left + 372, 16, 30, 30);
    comparisonBButton.setBounds (left + 402, 16, 30, 30);
    taglineArea = { w - 140, 14, 114, 34 };
    for (auto& b : modeButtons) b.setVisible (false);
    monoTag.setVisible (false);
    inLabel.setBounds (15, 77, 74, 17);
    outLabel.setBounds (w - 89, 77, 74, 17);
    inGain.setBounds (16, 110, 68, dashTop - 125);
    outGain.setBounds (w - 88, 110, 68, dashTop - 125);
    for (auto* fader : { &inGain, &outGain })
        fader->setMouseDragSensitivity (juce::jmax (1, fader->getLookAndFeel().getSliderLayout (*fader).sliderBounds.getHeight()));
    inMeterArea = { 22, 135, 26, dashTop - 182 };
    outMeterArea = { w - 81, 135, 26, dashTop - 182 };
    curveArea = rookeq::gauge::plotBounds (w, h);
    analyzerLayer.setBounds (curveArea);
    curveStaticLayer.setBounds (101, 64, w - 202, dashTop - 65);
    bandOverview.setVisible (true);
    // Each side has ten grid cells and four equal margins around the centre 28%.
    const int cell = juce::jlimit (32, 48, w / 33);
    const int bands = gridWidth (kBandColumns, cell);
    const int side = juce::roundToInt (0.36f * float (w));
    const int inset = juce::jmax (7, (side - bands - gridWidth (kFilterColumns, cell) + 2) / 4);
    bandOverview.setBounds (inset, dashTop + 6, bands, 132);
    const int panelX = bandOverview.getRight() + inset;
    panel.setBounds (panelX, dashTop + 6, w - panelX, 132);
    panel.layoutControls (cell, inset);
    rangeBox.setVisible (false);
    rangeBox.setBounds (curveArea.getRight() - 92, curveArea.getY() + 4, 88, 22);
    analyzerPanel.setBounds (curveArea.getRight() - AnalyzerPanel::kW,
                             curveArea.getY(), AnalyzerPanel::kW, AnalyzerPanel::kH);
}

void RookEQEditor::paint (juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState saved (g);
    g.addTransform (juce::AffineTransform::scale (interfaceScale()));
    paintConsole (g);
}

void RookEQEditor::resized()
{
    hint.setVisible (false);
    hintTarget = nullptr;
    hintDwellTicks = 0;

    const float scale = interfaceScale();
    const int scaledMinW = juce::roundToInt (float (kMinW) * scale);
    const int scaledMinH = juce::roundToInt (float (kMinH) * scale);
    if (storeWindowState && settleTicks <= 0
        && getWidth() >= scaledMinW && getHeight() >= scaledMinH)
    {
        if (processorRef.editorWidth.load() != getWidth()
            || processorRef.editorHeight.load() != getHeight())
        {
            processorRef.editorWidth  = getWidth();
            processorRef.editorHeight = getHeight();
            ROOKEQ_LOG (processorRef.diagnostics(),
                "editor resized to " + juce::String (getWidth())
                    + "x" + juce::String (getHeight()), {});
        }
    }
    else if (storeWindowState)
    {
        ROOKEQ_LOG (processorRef.diagnostics(),
            "editor resize NOT recorded (" + juce::String (settleTicks > 0 ? "settling" : "below limits")
                + ") " + juce::String (getWidth()) + "x" + juce::String (getHeight()), {});
    }

    applyInterfaceScaleToChildren();
    layoutConsole();
}
