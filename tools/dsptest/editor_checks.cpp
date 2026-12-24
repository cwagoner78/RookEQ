#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "plugin/RookEQFonts.h"
#include "plugin/ValueFormat.h"
#include "plugin/ProblemReportDialog.h"

struct RookEQEditorTestAccess
{
    static RookEQEditor* createEditor (RookEQProcessor& p, const juce::File& settings = {})
    { return new RookEQEditor (p, settings); }
    static void attachUpdates (RookEQEditor& e, rookeq::UpdateChecker& checker)
    {
        e.updates = &checker;
        e.pollUpdates();
    }
    static bool updateVisible (const RookEQEditor& e) { return e.updateLink.isVisible(); }
    static bool updateFits (const RookEQEditor& e)
    {
        const auto area = e.updateLink.getBounds();
        return e.updateLink.getParentComponent() == &e.panel && e.panel.getLocalBounds().contains (area)
            && area.getY() >= e.saturationDrive.getBottom() && area.getBottom() <= e.linearPhase.getY()
            && area.getX() >= e.saturationStyle.getX();
    }
    static int selectedTheme (const RookEQEditor& e) { return e.editorThemeId; }
    static int storedTheme (const juce::File& settings) { return RookEQEditor::readThemePreference (settings); }
    static bool storeTheme (const juce::File& settings, int id)
    { return RookEQEditor::writeThemePreference (settings, id); }
    static void pollTheme (RookEQEditor& e)
    { for (int tick = 0; tick < 60; ++tick) e.timerCallback(); }
    static juce::Component& inputListenButton (RookEQEditor& e) { return e.tag.dynAuditionBtn; }
    static juce::Component& thresholdMeter (RookEQEditor& e) { return e.tag.dynMeter; }
    static juce::Button& phaseButton (RookEQEditor& e) { return e.linearPhase; }
    static juce::ComboBox& saturation (RookEQEditor& e) { return e.saturationStyle; }
    static juce::Slider& drive (RookEQEditor& e) { return e.saturationDrive; }
    static std::vector<juce::Component*> namedControls (RookEQEditor& e)
    {
        return { &e.settingsButton, &e.presetBtn, &e.previousPresetButton, &e.nextPresetButton,
                 &e.linearPhase,
                 &e.undoButton, &e.redoButton, &e.comparisonAButton, &e.comparisonBButton,
                 &e.copyComparisonButton, &e.bypass, &e.resetButton, &e.panel.freq,
                 &e.panel.gain, &e.panel.q, &e.panel.modeBox, &e.panel.slopeBox,
                 &e.tag.dynExpandBtn, &e.tag.listenBtn, &e.tag.dynOnBtn, &e.tag.dynAuditionBtn,
                 &e.tag.dynExternal, &e.tag.dynAttack, &e.tag.dynRelease, &e.tag.dynMeter,
                 &e.bandOverview.buttons[0], &e.bandOverview.buttons[1] };
    }
    static void openShape (RookEQEditor& e)
    { e.openShapePicker (e.panel.shapeBtn.getScreenBounds(), 0, e.theme().accent, {}); }
    static bool shapeOpen (const RookEQEditor& e) { return e.shapePickerOpen; }
    static void openSlope (RookEQEditor& e)
    { e.openSlopePicker (e.panel.slopeBox.getScreenBounds(), 12, e.theme().accent, {}); }
    static bool slopeOpen (const RookEQEditor& e) { return e.slopePickerOpen; }
    static void exportDiagnostics (RookEQEditor& e) { e.exportDiagnosticReport(); }
    static void reportProblem (RookEQEditor& e) { e.reportProblem(); }
    static rookeq::ProblemReportDialog* problemDialog (RookEQEditor& e)
    { return dynamic_cast<rookeq::ProblemReportDialog*> (e.problemDialog.get()); }
    static void submitProblem (rookeq::ProblemReportDialog& d, const juce::File& file = {}) { d.submit (file); }
    static bool canSend (rookeq::ProblemReportDialog& d) { return d.content.send.isVisible(); }
    static bool canSave (rookeq::ProblemReportDialog& d) { return d.content.save.isVisible(); }
    static juce::TextEditor& problemDescription (rookeq::ProblemReportDialog& d) { return d.content.description; }
    static juce::String problemStatus (rookeq::ProblemReportDialog& d) { return d.content.status.getText(); }
    static void selectTheme (RookEQEditor& e, int theme)
    { e.chooseTheme (theme); }
    static void hover (RookEQEditor& e, int band) { e.hoverBand = band; }
    static bool live (RookEQEditor& e, int band) { return e.handles[size_t (band)].live
                                                        && e.handles[size_t (band)].inView; }
    static juce::Point<float> node (RookEQEditor& e, int band) { return e.handles[size_t (band)].pos; }
    static juce::Slider& panelGain (RookEQEditor& e) { return e.panel.gain; }
    static juce::Slider& panelQ (RookEQEditor& e)    { return e.panel.q; }
    static juce::Slider& panelFreq (RookEQEditor& e) { return e.panel.freq; }
    static juce::ComboBox& panelSlope (RookEQEditor& e) { return e.panel.slopeBox; }
    static juce::ComboBox& panelMode (RookEQEditor& e) { return e.panel.modeBox; }
    static juce::Button& panelDelete (RookEQEditor& e) { return e.panel.deleteBtn; }
    static juce::Component* panelTabTarget (juce::Slider& from)
    {
        auto findTextBox = [] (juce::Slider& slider) -> juce::Label*
        {
            for (auto* child : slider.getChildren())
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    return label;
            return nullptr;
        };

        auto* fromTextBox = findTextBox (from);
        if (fromTextBox == nullptr)
            return nullptr;

        juce::KeyboardFocusTraverser traverser;
        return traverser.getNextComponent (fromTextBox);
    }
    static bool panelTabMovesTo (juce::Slider& from, juce::Slider& expected)
    {
        for (auto* child : expected.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                return panelTabTarget (from) == label;
        return false;
    }
    static juce::Slider& dynAttack (RookEQEditor& e) { return e.tag.dynAttack; }
    static juce::Slider& dynRelease (RookEQEditor& e){ return e.tag.dynRelease; }
    static void clickDynamicsDrawer (RookEQEditor& e) { e.tag.dynExpandBtn.onClick(); }
    static void clickDynamicsOn (RookEQEditor& e)
    {
        e.tag.dynOnBtn.setToggleState (! e.tag.dynOnBtn.getToggleState(),
                                       juce::sendNotificationSync);
    }
    static bool dynamicsDrawerOpen (const RookEQEditor& e) { return e.tag.dynExpanded; }
    static bool dynamicsOnVisible (const RookEQEditor& e) { return e.tag.dynOnBtn.isVisible(); }
    static bool tagVisible (const RookEQEditor& e) { return e.tag.isVisible(); }
    static float tagOpacity (const RookEQEditor& e) { return e.tag.getAlpha(); }
    static juce::Rectangle<int> tagBounds (const RookEQEditor& e) { return e.tag.getBounds(); }
    static juce::Image tagImage (RookEQEditor& e, float scale)
    { return e.tag.createComponentSnapshot (e.tag.getLocalBounds(), true, scale, juce::SoftwareImageType()); }
    static void beginBandListen (RookEQEditor& e)
    {
        const auto centre = e.tag.listenBtn.getLocalBounds().getCentre().toFloat();
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent event (
            juce::Desktop::getInstance().getMainMouseSource(), centre,
            juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
            0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &e.tag.listenBtn, &e.tag.listenBtn,
            now, centre, now, 1, false);
        e.listenPressed (event);
    }
    static void endBandListen (RookEQEditor& e) { e.listenReleased(); }
    static void latchInputClip (RookEQEditor& e)
    {
        e.inMeter.clipped[0] = true;
        e.inMeter.clipped[1] = true;
    }
    static bool meterRowsFit (const RookEQEditor& e)
    {
        const auto fits = [&] (juce::Rectangle<int> area, const juce::Label& caption, const juce::Slider& trim)
        {
            const auto row = e.meterPeakRow (area);
            const auto pixels = row.toFloat() * e.interfaceScale();
            return row.getY() >= caption.getBottom() && row.getBottom() <= trim.getY()
                && std::abs (row.getCentreX() - caption.getBounds().getCentreX()) <= 1
                && e.meterRepaintBounds (area).contains (pixels.getSmallestIntegerContainer());
        };
        return fits (e.inMeterArea, e.inLabel, e.inGain) && fits (e.outMeterArea, e.outLabel, e.outGain);
    }
    static void readPeaks (RookEQEditor& e)
    {
        e.updateMeter (e.inMeter, e.processorRef.inputLevels());
        e.updateMeter (e.outMeter, e.processorRef.outputLevels());
    }
    static juce::String inputPeak (const RookEQEditor& e) { return e.inMeter.peakText(); }
    static juce::String outputPeak (const RookEQEditor& e) { return e.outMeter.peakText(); }
    static bool outputClipped (const RookEQEditor& e) { return e.outMeter.clipped[0] || e.outMeter.clipped[1]; }
    static void leaveCurve (RookEQEditor& e)
    {
        e.hoverBand = -1;
        e.mouseOverCurve = false;
    }
    static void select (RookEQEditor& e, int band) { e.selectedBand = band; e.timerCallback(); }
    static void gaugeReview (RookEQEditor& e)
    {
        e.stopTimer();
        e.presetBtn.name = "Modern Mix";
        e.presetBtn.modified = false;
        e.hoverBand = -1;
        e.mouseOverCurve = false;
        e.tag.setVisible (false);
    }
    static double rate (const RookEQEditor& e) { return e.displaySampleRate; }
    static juce::Rectangle<int> plot (const RookEQEditor& e) { return e.curveArea; }
    static juce::Rectangle<int> analyzerBounds (const RookEQEditor& e) { return e.analyzerPanel.getBounds(); }
    static juce::Colour textColour (const RookEQEditor& e) { return e.theme().text; }
    static void analyzerOn (RookEQEditor& e, bool on)
    { e.analyzerPanel.onToggle.setToggleState (on, juce::sendNotificationSync); }
    static void analyzerSource (RookEQEditor& e, int source)
    { e.analyzerSource.setSelectedItemIndex (source, juce::sendNotificationSync); }
    static bool analyzerPreferencesMatch (RookEQEditor& e, int on, int source,
                                          int block, int smooth, int speed,
                                          int hold, int holdTime)
    {
        e.timerCallback();
        return e.analyzerPanel.onToggle.getToggleState() == (on != 0)
            && e.analyzerSource.getSelectedItemIndex() == source
            && e.analyzerBlock.getSelectedItemIndex() == block
            && e.analyzerSmooth.getSelectedItemIndex() == smooth
            && e.analyzerSpeed.getSelectedItemIndex() == speed
            && e.analyzerHold.getToggleState() == (hold != 0)
            && e.analyzerHoldTime.getSelectedItemIndex() == holdTime;
    }
    static void analyzerFreeze (RookEQEditor& e, bool freeze)
    { e.analyzerFreeze.setToggleState (freeze, juce::sendNotificationSync); }
    static bool analyzerFrozen (const RookEQEditor& e) { return e.analyzerFreeze.getToggleState(); }
    static void updateAnalyzer (RookEQEditor& e) { e.updateAnalyzer(); }
    static bool analyzerHasFrame (const RookEQEditor& e) { return e.analyzerHasFrame; }
    static bool analyzerCompareHasFrame (const RookEQEditor& e) { return e.analyzerCompareHasFrame; }
    static std::vector<double> analyzerTrace (const RookEQEditor& e) { return e.analyzerTraceDb; }
    static juce::String dynMaxText (const RookEQEditor& e) { return e.tag.dynMaxValue.getText(); }
    static juce::String dynNowText (const RookEQEditor& e) { return e.tag.dynNowValue.getText(); }
    static juce::String dynThresholdText (const RookEQEditor& e) { return e.tag.dynThresholdValue.getText(); }
    static juce::String sidechainText (const RookEQEditor& e) { return e.tag.dynExternal.getButtonText(); }
    static juce::String sidechainTooltip (RookEQEditor& e) { return e.tag.dynExternal.getTooltip(); }
    static bool sidechainControlsVisible (const RookEQEditor& e)
    { return e.tag.dynExternal.isVisible() && e.tag.dynAuditionBtn.isVisible(); }
    static bool sidechainControlsEnabled (const RookEQEditor& e)
    { return e.tag.dynExternal.isEnabled() && e.tag.dynAuditionBtn.isEnabled(); }
    static bool sidechainControlsDisabled (const RookEQEditor& e)
    { return ! e.tag.dynExternal.isEnabled() && ! e.tag.dynAuditionBtn.isEnabled(); }
    static int dynamicsControlSpan (const RookEQEditor& e)
    { return e.tag.dynAuditionBtn.getRight() - e.tag.dynOnBtn.getX(); }
    static bool collapsedHeaderFits (const RookEQEditor& e)
    {
        return e.tag.getLocalBounds().contains (e.tag.dynExpandBtn.getBounds())
            && e.tag.getLocalBounds().contains (e.tag.listenBtn.getBounds())
            && ! e.tag.dynOnBtn.isVisible() && ! e.tag.dynExternal.isVisible()
            && ! e.tag.dynAuditionBtn.isVisible();
    }
    static bool compactHeaderAligned (const RookEQEditor& e)
    {
        return e.tag.dynExpandBtn.getWidth() == 24
            && e.tag.listenBtn.getWidth() == 24
            && e.tag.dynExpandBtn.getY() == e.tag.listenBtn.getY()
            && e.tag.dynExpandBtn.getHeight() == e.tag.listenBtn.getHeight()
            && e.tag.listenBtn.getX() - e.tag.dynExpandBtn.getRight() == 4
            && e.tag.listenBtn.getRight() == e.tag.getWidth() - 6;
    }
    static bool dynamicsControlsFit (RookEQEditor& e)
    {
        const int firstGap = e.tag.dynExternal.getX() - e.tag.dynOnBtn.getRight();
        const int secondGap = e.tag.dynAuditionBtn.getX() - e.tag.dynExternal.getRight();
        return e.tag.dynOnBtn.getWidth() == e.tag.dynAuditionBtn.getWidth()
            && e.tag.dynOnBtn.getWidth() == e.tag.dynExternal.getWidth()
            && e.tag.dynOnBtn.getHeight() == e.tag.dynExternal.getHeight()
            && e.tag.dynExternal.getHeight() == e.tag.dynAuditionBtn.getHeight()
            && firstGap == secondGap
            && e.tag.dynOnBtn.getY() >= e.tag.dynExpandBtn.getBottom() + 4
            && e.tag.dynAuditionBtn.getBottom() <= e.tag.dynAttack.getY()
            && e.tag.dynAuditionBtn.getButtonText() == "IN"
            && e.tag.dynAuditionBtn.getTooltip().startsWith ("Listen to the sidechain input.");
    }
    static bool sidechainSelected (const RookEQEditor& e) { return e.tag.dynExternal.getToggleState(); }
    static bool dynReadoutsFit (RookEQEditor& e)
    {
        juce::Rectangle<int> readoutBounds;
        for (auto* label : { &e.tag.dynMaxValue, &e.tag.dynNowValue,
                              &e.tag.dynThresholdValue })
        {
            auto& look = label->getLookAndFeel();
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText (look.getLabelFont (*label), label->getText(), 0.0f, 0.0f);
            const auto textBounds = look.getLabelBorderSize (*label)
                                     .subtractedFrom (label->getLocalBounds());
            if (glyphs.getBoundingBox (0, glyphs.getNumGlyphs(), false).getWidth()
                    > float (textBounds.getWidth()))
                return false;
            readoutBounds = readoutBounds.getUnion (label->getBounds());
        }
        const auto knobBounds = e.tag.dynAttack.getBounds().getUnion (e.tag.dynRelease.getBounds());
        return e.tag.getLocalBounds().contains (readoutBounds)
            && e.tag.getLocalBounds().contains (knobBounds)
            && ! readoutBounds.intersects (knobBounds);
    }
    static juce::Image curve (RookEQEditor& e)
    {
        juce::Image image (juce::Image::RGB, e.curveArea.getWidth(), e.curveArea.getHeight(), true);
        juce::Graphics g (image);
        g.setOrigin (-e.curveArea.getX(), -e.curveArea.getY());
        e.drawCurve (g, e.curveArea);
        return image;
    }
    static void down (RookEQEditor& e, const juce::MouseEvent& m) { e.mouseDown (m); }
    static void move (RookEQEditor& e, const juce::MouseEvent& m) { e.mouseMove (m); }
    static void drag (RookEQEditor& e, const juce::MouseEvent& m) { e.mouseDrag (m); }
    static void up (RookEQEditor& e, const juce::MouseEvent& m)   { e.mouseUp (m); }
    static void wheel (RookEQEditor& e, const juce::MouseEvent& m, const juce::MouseWheelDetails& w)
    { e.mouseWheelMove (m, w); }
    static void tick (RookEQEditor& e) { e.timerCallback(); }
    static void stop (RookEQEditor& e) { e.stopTimer(); }
    static juce::Button& drawerButton (RookEQEditor& e) { return e.tag.dynExpandBtn; }
    static juce::Button& dynamicsPower (RookEQEditor& e) { return e.tag.dynOnBtn; }
    static juce::Component& listenButton (RookEQEditor& e) { return e.tag.listenBtn; }
    static void listenDown (RookEQEditor& e, const juce::MouseEvent& event) { e.listenHoldListener.mouseDown (event); }
    static void listenUp (RookEQEditor& e, const juce::MouseEvent& event) { e.listenHoldListener.mouseUp (event); }
    static bool rebuild (RookEQEditor& e) { return e.rebuildDisplayDesigns(); }
    static bool liveDynamics (const RookEQEditor& e) { return e.anyLiveDynamicsActive; }
    static int previewBand (const RookEQEditor& e) { return e.offPreviewBand; }
    static bool stalled (const RookEQEditor& e) { return e.analyzerWasStalled; }
    static void markFftWorkspace (RookEQEditor& e)
    { e.analyzerRe[0] = 123456.0; e.analyzerIm[0] = -654321.0; }
    static bool fftWorkspaceUntouched (const RookEQEditor& e)
    { return e.analyzerRe[0] == 123456.0 && e.analyzerIm[0] == -654321.0; }
    static std::vector<double> analyzerHoldTrace (const RookEQEditor& e) { return e.analyzerHoldDb; }
    static void analyzerBlock (RookEQEditor& e, int index)
    { e.analyzerBlock.setSelectedItemIndex (index, juce::sendNotificationSync); }
    static std::uint64_t analyzerStateHash (const RookEQEditor& e)
    {
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto* values : { &e.analyzerPower, &e.analyzerAvgPower, &e.analyzerBinDb,
                                   &e.analyzerRawDb, &e.analyzerSmoothDb, &e.analyzerTraceDb,
                                   &e.analyzerHoldDb, &e.analyzerHoldDisplayDb, &e.analyzerTraceTailDb,
                                   &e.analyzerHoldTailDb, &e.analyzerComparePower, &e.analyzerCompareAvgPower,
                                   &e.analyzerCompareTraceDb, &e.analyzerCompareTraceTailDb })
            for (double value : *values)
            {
                std::uint64_t bits;
                std::memcpy (&bits, &value, sizeof (bits));
                hash = (hash ^ bits) * 1099511628211ull;
            }
        for (int dwell : e.analyzerHoldDwell)
            hash = (hash ^ std::uint64_t (dwell)) * 1099511628211ull;
        return hash;
    }
    static bool undoEnabled (const RookEQEditor& e) { return e.undoButton.isEnabled(); }
    static bool redoEnabled (const RookEQEditor& e) { return e.redoButton.isEnabled(); }
    static void clickUndo (RookEQEditor& e) { e.undoButton.onClick(); }
    static void clickRedo (RookEQEditor& e) { e.redoButton.onClick(); }
    static juce::Rectangle<int> undoBounds (const RookEQEditor& e) { return e.undoButton.getBounds(); }
    static juce::Rectangle<int> redoBounds (const RookEQEditor& e) { return e.redoButton.getBounds(); }
    static bool undoRedoUseGlyphs (const RookEQEditor& e)
    { return e.undoButton.icon == rookeq::Icon::undo && e.redoButton.icon == rookeq::Icon::redo; }
    static float buttonContrast (RookEQEditor& editor, juce::Button& button)
    {
        const auto image = editor.createComponentSnapshot (editor.getLocalBounds());
        const auto bounds = button.getBounds();
        float darkest = 1.0f;
        float lightest = 0.0f;
        for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
            for (int x = bounds.getX(); x < bounds.getRight(); ++x)
            {
                const float brightness = image.getPixelAt (x, y).getBrightness();
                darkest = juce::jmin (darkest, brightness);
                lightest = juce::jmax (lightest, brightness);
            }
        return lightest - darkest;
    }
    static float undoContrast (RookEQEditor& e) { return buttonContrast (e, e.undoButton); }
    static float redoContrast (RookEQEditor& e) { return buttonContrast (e, e.redoButton); }
    static juce::Rectangle<int> themeBounds (const RookEQEditor& e) { return e.themeBox.getBounds(); }
    static bool placementModeLabelsAreSemantic (const RookEQEditor& e)
    {
        return e.modeButtons[0].text == "LR"
            && e.modeButtons[1].text == "M"
            && e.modeButtons[2].text == "S";
    }
    static bool rangeTextFits (RookEQEditor& e)
    {
        const auto font = e.lookAndFeel.getComboBoxFont (e.rangeBox);
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (font, juce::String::fromUTF8 ("\xc2\xb1") + "30 dB", 0.0f, 0.0f);
        return e.rangeBox.getWidth() >= 88 && e.rangeBox.getHeight() >= 22
            && glyphs.getBoundingBox (0, glyphs.getNumGlyphs(), false).getWidth()
                <= float (e.rangeBox.getWidth() - 28);
    }
    static bool controlCaptionsReadable (const RookEQEditor& e)
    {
        return e.panel.freqLab.getFont().getHeight() >= 11.0f
            && e.panel.qLab.getFont().getHeight() >= 11.0f
            && e.tag.dynAttackLab.getFont().getHeight() >= 10.5f
            && e.tag.dynReleaseLab.getFont().getHeight() >= 10.5f
            && e.panel.freqLab.findColour (juce::Label::textColourId) == e.theme().textDim
            && e.tag.dynAttackLab.findColour (juce::Label::textColourId) == e.theme().textDim;
    }
    static int sliderTextBoxHeight (juce::Slider& slider)
    {
        for (auto* child : slider.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                return label->getHeight();
        return 0;
    }
    static float gridLabelAlpha (const RookEQEditor& e) { return e.theme().gridLabel.getFloatAlpha(); }
    static int scaleChoiceCount (const RookEQEditor& e) { return e.scaleBox.getNumItems(); }
    static void selectScale (RookEQEditor& e, int percent)
    { e.scaleBox.setSelectedId (percent, juce::sendNotificationSync); }
    static int scalePercent (const RookEQEditor& e) { return e.interfaceScalePercent; }
    static float themeTransformScale (const RookEQEditor& e) { return e.themeBox.getTransform().mat00; }
    static bool comparisonASelected (const RookEQEditor& e) { return e.comparisonAButton.getToggleState(); }
    static bool comparisonBSelected (const RookEQEditor& e) { return e.comparisonBButton.getToggleState(); }
    static void clickComparisonA (RookEQEditor& e) { e.comparisonAButton.onClick(); }
    static void clickCopyComparison (RookEQEditor& e) { e.copyComparisonButton.onClick(); }
    static float copyAccentLevel (RookEQEditor& e, bool destination = false)
    {
        auto& button = destination ? e.comparisonBButton : e.copyComparisonButton;
        const auto image = button.createComponentSnapshot (button.getLocalBounds());
        if (image.getWidth() <= 0 || image.getHeight() <= 0) return 0.0f;
        float sum = 0.0f;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
            {
                const auto colour = image.getPixelAt (x, y);
                sum += float (colour.getRed()) - float (juce::jmax (colour.getGreen(), colour.getBlue()));
            }
        return sum / float (image.getWidth() * image.getHeight());
    }
    static juce::Image comparisonImage (RookEQEditor& e)
    {
        return e.createComponentSnapshot (e.comparisonAButton.getBounds().getUnion (
            e.comparisonBButton.getBounds()), true, 4.0f, juce::SoftwareImageType());
    }
    static void clickComparisonB (RookEQEditor& e) { e.comparisonBButton.onClick(); }
    static juce::Rectangle<int> comparisonABounds (const RookEQEditor& e) { return e.comparisonAButton.getBounds(); }
    static juce::Rectangle<int> copyComparisonBounds (const RookEQEditor& e) { return e.copyComparisonButton.getBounds(); }
    static juce::Rectangle<int> comparisonBBounds (const RookEQEditor& e) { return e.comparisonBButton.getBounds(); }
    static juce::Rectangle<int> previousPresetBounds (const RookEQEditor& e) { return e.previousPresetButton.getBounds(); }
    static juce::Rectangle<int> presetBounds (const RookEQEditor& e) { return e.presetBtn.getBounds(); }
    static juce::Rectangle<int> nextPresetBounds (const RookEQEditor& e) { return e.nextPresetButton.getBounds(); }
    static juce::Rectangle<int> settingsBounds (const RookEQEditor& e) { return e.settingsButton.getBounds(); }
    static juce::Rectangle<int> taglineBounds (const RookEQEditor& e) { return e.taglineArea; }
    static bool presetArrowsUseGlyphs (const RookEQEditor& e)
    { return e.previousPresetButton.icon == rookeq::Icon::arrowLeft
          && e.nextPresetButton.icon == rookeq::Icon::arrowRight; }
    static rookeq::Icon copyComparisonIcon (const RookEQEditor& e) { return e.copyComparisonButton.icon; }
    static juce::String copyComparisonTooltip (RookEQEditor& e) { return e.copyComparisonButton.getTooltip(); }
    static juce::Rectangle<int> bandOverviewBounds (const RookEQEditor& e)
    { return e.bandOverview.getBounds(); }
    static juce::Rectangle<int> bandPanelBounds (const RookEQEditor& e)
    { return e.panel.getBounds(); }
    static bool dashboardSymmetric (const RookEQEditor& e)
    {
        const auto& p = e.panel;
        const auto& bands = e.bandOverview;
        const int width = e.logicalBounds().getWidth();
        const int gain = p.gain.getBounds().getCentreX();
        const auto mirrored = [width] (juce::Rectangle<int> l, juce::Rectangle<int> r)
        {
            return l.getX() + r.getRight() == width && l.getRight() + r.getX() == width;
        };
        const auto output = e.saturationStyle.getBounds().getUnion (e.saturationDrive.getBounds());
        const auto filters = p.filterButtons.front().getBounds().getUnion (p.filterButtons.back().getBounds());
        return p.getX() + gain == width / 2
            && p.freq.getBounds().getCentreX() + p.q.getBounds().getCentreX() == 2 * gain
            && mirrored (bands.getBounds(), output.translated (p.getX(), 0))
            && mirrored (filters.translated (p.getX(), 0), p.modeBox.getBounds().translated (p.getX(), 0))
            && p.modeBox.getBounds().withY (p.slopeBox.getY()) == p.slopeBox.getBounds();
    }
    static juce::String panelShapeTitle (const RookEQEditor& e)
    { return e.panel.shapeBtn.getTitle(); }
    static juce::String panelShapeTooltip (RookEQEditor& e)
    { return e.panel.shapeBtn.getTooltip(); }
    static juce::Button* shapePickerButton (RookEQEditor& e, int shape)
    {
        for (auto& button : e.shapePicker.buttons)
            if (int (button.shape) == shape)
                return &button;
        return nullptr;
    }
    static bool bandOverviewState (const RookEQEditor& e, int band, bool occupied,
                                   bool enabled, rookeq::Placement placement,
                                   bool dynamics, bool selected)
    {
        const auto& button = e.bandOverview.buttons[size_t (band)];
        return button.occupied == occupied
            && button.bandEnabled == enabled
            && button.placement == placement
            && button.dynamicsOn == dynamics
            && button.selected == selected;
    }
    static float bandNumberBrightness (RookEQEditor& e, int band)
    {
        auto& button = e.bandOverview.buttons[size_t (band)];
        const auto image = button.createComponentSnapshot (button.getLocalBounds(), true, 2.0f,
                                                            juce::SoftwareImageType());
        float peak = 0.0f;
        for (int y = image.getHeight() / 4; y < 3 * image.getHeight() / 4; ++y)
            for (int x = image.getWidth() / 4; x < 3 * image.getWidth() / 4; ++x)
                peak = std::max (peak, image.getPixelAt (x, y).getPerceivedBrightness());
        return peak;
    }
    static void clickBandOverview (RookEQEditor& e, int band)
    { e.bandOverview.buttons[size_t (band)].onClick(); }
    static int selectedBand (const RookEQEditor& e) { return e.selectedBand; }
    static int panelBand (const RookEQEditor& e) { return e.panel.shownBand; }
    static int tagBand (const RookEQEditor& e) { return e.tag.shownBand; }
    static juce::Rectangle<float> cutReadout (const RookEQEditor& e, int band)
    { return e.cutFrequencyReadoutBounds (band, e.curveArea); }
    static float zeroY (const RookEQEditor& e)
    { return float (e.dbToY (0.0, e.curveArea, e.displayRangeDb)); }
    static juce::Image paintHandles (RookEQEditor& e)
    {
        juce::Image image (juce::Image::ARGB, e.getWidth(), e.getHeight(), true);
        juce::Graphics g (image);
        e.drawHandles (g, e.curveArea);
        return image;
    }
    static juce::Rectangle<float> brandBadgeBounds (const RookEQEditor& e) { return e.brandBadgeArea; }
    static juce::String presetName (const RookEQEditor& e) { return e.presetBtn.name; }
    static bool presetModified (const RookEQEditor& e) { return e.presetBtn.modified; }
    static juce::String presetTooltip (RookEQEditor& e) { return e.presetBtn.getTooltip(); }
    static bool loadPresetFile (RookEQEditor& e, const juce::File& f)
    { return e.loadPresetFile (f, false); }
    static void useRecentSettings (RookEQEditor& e, const juce::File& file) { e.recentPresetSettings = file; }
    static void browse (RookEQEditor& e, int direction) { e.browsePreset (direction); }
    static juce::File saveTarget (RookEQEditor& e) { return e.processorRef.presetFile(); }
    static bool save (RookEQEditor& e) { return e.writePresetFile (saveTarget (e)); }
    static bool saveAs (RookEQEditor& e, const juce::File& f) { return e.writePresetFile (f); }
    static bool anyShapeSelected (const RookEQEditor& e)
    {
        for (const auto& b : e.panel.filterButtons)
            if (b.getToggleState()) return true;
        return false;
    }
    static juce::RecentlyOpenedFilesList recentPresets (const juce::File& settings)
    { return RookEQEditor::readRecentPresets (settings); }
    static bool rememberRecentPreset (const juce::File& preset, const juce::File& settings)
    { return RookEQEditor::rememberRecentPreset (preset, settings); }
};
using TA = RookEQEditorTestAccess;

namespace
{
int checks = 0;
int failures = 0;

void expectTrue (bool ok, const char* what)
{
    ++checks;
    if (! ok) { ++failures; std::printf ("  FAIL %s\n", what); }
}

void setParam (RookEQProcessor& p, const juce::String& id, float v)
{
    if (auto* rp = p.state().getParameter (id))
        rp->setValueNotifyingHost (rp->convertTo0to1 (v));
}

float getParam (RookEQProcessor& p, const juce::String& id)
{
    return p.state().getRawParameterValue (id)->load();
}

float defaultOf (RookEQProcessor& p, const juce::String& id)
{
    auto* rp = p.state().getParameter (id);
    return rp->convertFrom0to1 (rp->getDefaultValue());
}

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

void diagnosticEditorChecks (const juce::File* snapshots = nullptr)
{
   #if ROOKEQ_ENABLE_LOGGING
    const auto root = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
        .getParentDirectory().getChildFile ("diagnostic-checks-" + juce::Uuid().toString());
    if (root.exists() || ! root.createDirectory())
    {
        expectTrue (false, "isolated diagnostic directory exists");
        return;
    }
    auto processor = std::make_unique<RookEQProcessor>();
    auto& log = processor->diagnostics();
    log.start ({}, root.getChildFile ("logs"), 20);
    std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (*processor));
    auto& editor = *dynamic_cast<RookEQEditor*> (base.get());
    TA::exportDiagnostics (editor);
    pump (40);
    auto* alert = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
    juce::String notice;
    if (alert != nullptr)
        for (auto* child : alert->getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child)) notice += label->getText();
    expectTrue (notice.contains ("Nothing is uploaded automatically") && notice.contains ("sampled plugin settings"),
                "export notice describes contents and upload consent");
    if (alert != nullptr)
    {
        expectTrue (alert->findColour (juce::AlertWindow::backgroundColourId) == rookeq::themeById (0).wellBg,
                    "diagnostic dialog uses the editor palette");
        if (snapshots != nullptr)
        {
            // The rounded alert leaves its outer corners unpainted.
            juce::Image image (juce::Image::RGB, alert->getWidth(), alert->getHeight(), true, juce::SoftwareImageType());
            {
                juce::Graphics g (image);
                alert->paintEntireComponent (g, true);
            }
            juce::FileOutputStream stream (snapshots->getChildFile ("export-notice.png"));
            stream.setPosition (0);
            stream.truncate();
            expectTrue (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream), "export notice screenshot saved");
        }
        alert->exitModalState (0);
        pump (40);
    }
    expectTrue (! root.getChildFile ("report.zip").exists(), "cancelling notice creates no report");
    TA::reportProblem (editor);
    pump (40);
    auto* problem = TA::problemDialog (editor);
    expectTrue (problem != nullptr && problem->isCurrentlyModal(), "problem form opens from the editor");
    if (problem != nullptr)
    {
        expectTrue (problem->findColour (juce::AlertWindow::backgroundColourId) == rookeq::themeById (0).wellBg,
                    "problem form inherits the editor palette");
        expectTrue (TA::canSave (*problem) && TA::canSend (*problem),
                    "the report form offers both sending and ZIP export");
        TA::submitProblem (*problem, root.getChildFile ("empty.zip"));
        expectTrue (TA::problemStatus (*problem).contains ("Describe the problem")
                        && ! root.getChildFile ("empty.zip").exists(),
                    "problem form rejects an empty description before work starts");
        TA::problemDescription (*problem).setText ("Audio drops out when I switch A/B during playback.");
        if (snapshots != nullptr)
        {
            const auto image = problem->createComponentSnapshot (problem->getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
            juce::FileOutputStream stream (snapshots->getChildFile ("problem-form.png"));
            stream.setPosition (0); stream.truncate();
            expectTrue (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream), "problem form screenshot saved");
        }
        problem->exitModalState (0);
        pump (40);
        expectTrue (! problem->isVisible(), "closing problem form hides it without submitting");
    }
    {
        int calls = 0;
        bool deliver = false;
        rookeq::ProblemReporter reporter (log, root.getChildFile ("form-outbox"),
            [&] (const juce::String& request, const std::atomic<bool>&)
            {
                ++calls;
                if (! deliver) return rookeq::ProblemReporter::Reply {};
                return rookeq::ProblemReporter::Reply { 200, "{\"id\":\"" + juce::JSON::parse (request)["id"].toString()
                    + "\",\"reference\":\"RQ-7\"}" };
            });
        auto form = std::make_unique<rookeq::ProblemReportDialog> (reporter, rookeq::themeById (0), &editor);
        expectTrue (TA::canSend (*form), "a configured transport enables sending");
        TA::problemDescription (*form).setText ("Retain this description after a failed send.");
        TA::submitProblem (*form);
        for (int i = 0; i < 250 && reporter.state().busy; ++i) pump (20);
        pump (120);
        expectTrue (calls == 1 && TA::problemStatus (*form).contains ("saved")
                    && TA::problemDescription (*form).getText().contains ("Retain this"), "failed send retains the visible draft");
        form.reset();
        form = std::make_unique<rookeq::ProblemReportDialog> (reporter, rookeq::themeById (0), &editor);
        expectTrue (TA::problemDescription (*form).getText().contains ("Retain this")
                    && TA::problemDescription (*form).isReadOnly(), "reopened dialog restores the pending payload without editing its identity");
        deliver = true;
        TA::submitProblem (*form);
        for (int i = 0; i < 250 && reporter.state().busy; ++i) pump (20);
        pump (120);
        expectTrue (calls == 2 && TA::problemStatus (*form).contains ("RQ-7"), "form displays the confirmed receipt");
        TA::submitProblem (*form);
        expectTrue (calls == 2 && TA::problemDescription (*form).getText().isEmpty()
                    && ! TA::problemDescription (*form).isReadOnly(), "new report after success clears the form without sending");
    }
    auto result = std::make_shared<int> (0);
    expectTrue (log.exportReport (root.getChildFile ("report.zip"), [result] (juce::Result r) { *result = r.wasOk() ? 1 : -1; }),
                "asynchronous export starts");
    expectTrue (! log.exportReport (root.getChildFile ("duplicate.zip"), [] (juce::Result) {}), "simultaneous export request is refused");
    TA::exportDiagnostics (editor);
    TA::reportProblem (editor);
    pump (40);
    base.reset();
    pump (40);
    expectTrue (juce::Component::getNumCurrentlyModalComponents() == 0, "editor teardown closes its diagnostic dialog");
    for (int i = 0; i < 250 && *result == 0; ++i) pump (20);
    expectTrue (*result == 1 && root.getChildFile ("report.zip").existsAsFile(), "export survives editor closure and completes on message thread");
    *result = 0;
    expectTrue (log.exportReport (root.getChildFile ("report.zip"), [result] (juce::Result r) { *result = r.failed() ? 1 : -1; }),
                "failed export can be requested again");
    for (int i = 0; i < 250 && *result == 0; ++i) pump (20);
    expectTrue (*result == 1, "asynchronous overwrite failure reaches caller");
    *result = 0;
    expectTrue (log.exportReport (root.getChildFile ("closing.zip"), [result] (juce::Result) { *result = 1; }),
                "export starts immediately before processor teardown");
    processor.reset();
    pump (80);
    expectTrue (*result == 0, "processor teardown cancels queued completion callbacks");
    expectTrue (root.deleteRecursively(), "diagnostic editor fixtures are cleaned");
   #else
    juce::ignoreUnused (snapshots);
   #endif
}

juce::MouseEvent eventAt (juce::Component& c, juce::Point<float> pos, int clicks, int modifiers = 0)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos,
                             juce::ModifierKeys (modifiers), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             &c, &c, now, pos, now, clicks, false);
}

void prepare (RookEQProcessor& p)
{
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (juce::AudioChannelSet::stereo());
    l.inputBuses.add (juce::AudioChannelSet::stereo());
    l.outputBuses.add (juce::AudioChannelSet::stereo());
    p.setBusesLayout (l);
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
}

void meterReadoutChecks()
{
    auto processor = std::make_unique<RookEQProcessor>();
    auto& p = *processor;
    setParam (p, "ingain", -6.0f);
    setParam (p, "outgain", -3.0f);
    prepare (p);
    std::unique_ptr<RookEQEditor> editor (TA::createEditor (p));
    auto& ed = *editor;
    TA::stop (ed);
    const auto silent = juce::String::fromUTF8 ("-\xe2\x88\x9e");
    expectTrue (TA::inputPeak (ed) == silent && TA::outputPeak (ed) == silent, "silent meters start at minus infinity");
    juce::AudioBuffer<float> block (4, 256);
    juce::MidiBuffer midi;
    block.clear();
    block.setSample (0, 0, 0.25f);
    block.setSample (1, 100, -1.0f);
    p.processBlock (block, midi);
    TA::readPeaks (ed);
    expectTrue (TA::inputPeak (ed) == "-6.0" && TA::outputPeak (ed) == "-9.0",
                "the stronger right-channel sample reads after input trim and after output trim");
    p.inputLevels().bump (0, 0.25f);
    p.outputLevels().bump (0, 2.0f);
    TA::readPeaks (ed);
    expectTrue (TA::inputPeak (ed) == "-6.0" && TA::outputPeak (ed) == "+6.0" && TA::outputClipped (ed),
                "a larger output peak appears immediately and input holds independently");
    for (int i = 0; i < 70; ++i) TA::readPeaks (ed);
    expectTrue (TA::inputPeak (ed) == "-6.0", "short peaks remain readable for the meter hold time");
    TA::readPeaks (ed);
    expectTrue (TA::inputPeak (ed) == "-12.0" && TA::outputPeak (ed) == "+6.0",
                "the next highest measured sample replaces an expired peak");
    TA::readPeaks (ed);
    expectTrue (TA::inputPeak (ed) == silent && TA::outputPeak (ed) == silent && TA::outputClipped (ed),
                "silence clears the peak but leaves the clip indicator latched");
    p.inputLevels().bump (0, 0.0001f);
    p.outputLevels().bump (1, 0.9999f);
    TA::readPeaks (ed);
    expectTrue (TA::inputPeak (ed) == "-80.0" && TA::outputPeak (ed) == "0.0",
                "readings cover quiet signals below the bars and avoid negative zero");
}

void twoBands (RookEQProcessor& p)
{
    setParam (p, "b1_on", 1.0f);
    setParam (p, "b1_shape", float (int (rookeq::Shape::bell)));
    setParam (p, "b1_freq", 1000.0f);
    setParam (p, "b1_gain", 6.0f);
    setParam (p, "b1_q", 1.0f);
    setParam (p, "b2_on", 1.0f);
    setParam (p, "b2_shape", float (int (rookeq::Shape::lowCut)));
    setParam (p, "b2_freq", 200.0f);
    setParam (p, "b2_q", 1.0f);
    setParam (p, "b2_gain", 5.0f);
}

void graphInteractionChecks (const juce::File* directory = nullptr)
{
    std::puts ("graph selection and cutoff readouts");
    for (const auto shape : { rookeq::Shape::bell, rookeq::Shape::highCut })
    {
        RookEQProcessor p;
        prepare (p);
        setParam (p, "b1_on", 1.0f);
        setParam (p, "b1_shape", float (int (shape)));
        setParam (p, "b1_freq", 1000.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        TA::stop (ed);
        TA::select (ed, 0);
        const auto node = TA::node (ed, 0);
        const auto emptyPoint = node + juce::Point<float> (80.0f, 0.0f);
        const auto handles = TA::paintHandles (ed);
        const auto centre = node.toInt();
        expectTrue (handles.getPixelAt (centre.x, centre.y).getAlpha() > 0,
                    "the selected handle is painted at its hit target");
        bool clear = true;
        for (int x = centre.x + 16; x <= emptyPoint.toInt().x; ++x)
            clear &= handles.getPixelAt (x, centre.y).getAlpha() == 0;
        expectTrue (clear, "a single selected handle has no horizontal connector or second dot");
        TA::move (ed, eventAt (ed, emptyPoint, 0));
        for (int i = 0; i < 80; ++i) TA::tick (ed);
        expectTrue (! TA::tagVisible (ed), "empty curve space leaves the floating tag hidden");
        TA::move (ed, eventAt (ed, node + juce::Point<float> (0.0f, 29.0f), 0));
        for (int i = 0; i < 80; ++i) TA::tick (ed);
        expectTrue (TA::tagVisible (ed) && TA::tagBand (ed) == 0, "tag appears within 30 pixels of a band");
        TA::move (ed, eventAt (ed, node + juce::Point<float> (0.0f, 31.0f), 0));
        for (int i = 0; i < 80; ++i) TA::tick (ed);
        expectTrue (! TA::tagVisible (ed), "tag fades out beyond the 30-pixel proximity region");
        TA::panelQ (ed).setValue (2.0, juce::sendNotificationSync);
        expectTrue (std::abs (getParam (p, "b1_q") - 2.0f) < 0.001f,
                    "the Q control still edits the selected band's processor parameter");

        const auto click = eventAt (ed, emptyPoint, 1);
        TA::down (ed, click);
        TA::up (ed, click);
        expectTrue (TA::selectedBand (ed) == 1 && getParam (p, "b2_on") == 1.0f,
                    "clicking beside a selected node creates a new band");
    }
    for (const auto shape : { rookeq::Shape::lowCut, rookeq::Shape::highCut })
        for (const float q : { 0.4f, 2.0f })
            for (const float frequency : { 22.0f, 150.0f, 11585.0f, 19000.0f })
            {
                RookEQProcessor p;
                prepare (p);
                twoBands (p);
                setParam (p, "b1_shape", float (int (shape)));
                setParam (p, "b1_freq", frequency);
                setParam (p, "b1_q", q);
                std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
                auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
                ed.setVisible (true);
                ed.setSize (1180, 620);
                TA::stop (ed);
                TA::select (ed, 1);
                TA::hover (ed, 1);
                for (int i = 0; i < 24; ++i) TA::tick (ed);
                const auto start = TA::node (ed, 0);
                const auto down = eventAt (ed, start, 1, juce::ModifierKeys::leftButtonModifier);
                TA::down (ed, down);
                expectTrue (TA::selectedBand (ed) == 0 && TA::panelBand (ed) == 0
                                && TA::tagBand (ed) == 0
                                && TA::bandOverviewState (ed, 0, true, true,
                                    rookeq::Placement::stereo, false, true),
                            "grabbing another node immediately switches selector, controls and tag");
                TA::tick (ed);
                const auto readout = TA::cutReadout (ed, 0);
                expectTrue (TA::plot (ed).toFloat().contains (readout)
                                && readout.getBottom() < juce::jmin (start.y, TA::zeroY (ed)),
                            "HP and LP frequency labels stay above zero or a higher node, inside the plot");
                expectTrue (! TA::tagBounds (ed).toFloat().intersects (readout),
                            "the floating tag cannot cover the cutoff frequency label");
                if (directory != nullptr && frequency == 11585.0f)
                {
                    const auto name = juce::String (shape == rookeq::Shape::lowCut ? "hp" : "lp")
                        + (q < 1.0f ? "-below-zero.png" : "-above-zero.png");
                    juce::FileOutputStream stream (directory->getChildFile (name));
                    stream.setPosition (0); stream.truncate();
                    const auto image = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f,
                                                                     juce::SoftwareImageType());
                    expectTrue (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream),
                                "cutoff drag image saved");
                }
                const float dx = frequency < 1000.0f ? 80.0f : -80.0f;
                const auto moved = eventAt (ed, start + juce::Point<float> (dx, 0.0f), 1,
                                            juce::ModifierKeys::leftButtonModifier);
                TA::drag (ed, moved);
                TA::tick (ed);
                const auto movedReadout = TA::cutReadout (ed, 0);
                expectTrue ((movedReadout.getCentreX() - readout.getCentreX()) * dx > 0.0f
                                && std::abs (movedReadout.getY() - readout.getY()) < 0.1f
                                && std::abs (getParam (p, "b2_freq") - 200.0f) < 0.01f
                                && TA::panelBand (ed) == 0,
                            "horizontal cutoff drag moves its readout and leaves the previous band untouched");
                TA::up (ed, moved);
            }
    RookEQProcessor p;
    prepare (p);
    twoBands (p);
    std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
    auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
    ed.setVisible (true);
    TA::select (ed, 1);
    TA::hover (ed, 0); TA::tick (ed);
    auto& listen = TA::listenButton (ed);
    const auto hold = eventAt (listen, listen.getLocalBounds().getCentre().toFloat(), 1,
                               juce::ModifierKeys::leftButtonModifier);
    TA::listenDown (ed, hold);
    expectTrue (p.listenBand.load() == 0 && TA::selectedBand (ed) == 0 && TA::panelBand (ed) == 0,
                "holding a hovered band's Listen control also selects that band");
    TA::listenUp (ed, hold);
}

void accessibilityChecks()
{
    juce::Component host;
    host.addToDesktop (juce::ComponentPeer::windowIsTemporary);
    RookEQProcessor p;
    prepare (p);
    twoBands (p);
    juce::AudioBuffer<float> block (4, 256);
    block.clear();
    juce::MidiBuffer midi;
    p.processBlock (block, midi);
    std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
    auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
    host.addAndMakeVisible (ed);
    TA::select (ed, 0);
    expectTrue (ed.keyPressed (juce::KeyPress (juce::KeyPress::F6Key)) && TA::tagVisible (ed),
                "F6 exposes the selected band's controls without pointer hover");
    TA::clickDynamicsDrawer (ed);
    TA::tick (ed);
    for (auto* control : TA::namedControls (ed))
    {
        auto* handler = control->getAccessibilityHandler();
        expectTrue (handler != nullptr && handler->getTitle().isNotEmpty(),
                    "interactive controls expose an accessible name");
        expectTrue (control->hasFocusOutline(), "interactive controls opt into visible keyboard focus");
        if (auto* slider = dynamic_cast<juce::Slider*> (control))
            for (auto* child : slider->getChildren())
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    expectTrue (label->getTitle() == slider->getTitle(),
                                "keyboard value fields retain their parameter names");
    }
    auto* gainHandler = TA::panelGain (ed).getAccessibilityHandler();
    auto* value = gainHandler != nullptr ? gainHandler->getValueInterface() : nullptr;
    expectTrue (value != nullptr && ! value->isReadOnly(), "gain exposes editable accessibility value");
    if (value != nullptr)
    {
        value->setValueAsString ("9 dB");
        expectTrue (std::abs (p.state().getRawParameterValue ("b1_gain")->load() - 9.0f) < 0.01f,
                    "accessible value editing reaches the processor");
    }
    auto& threshold = TA::thresholdMeter (ed);
    auto* thresholdHandler = threshold.getAccessibilityHandler();
    auto* thresholdValue = thresholdHandler != nullptr ? thresholdHandler->getValueInterface() : nullptr;
    expectTrue (thresholdValue != nullptr, "threshold exposes an accessibility value");
    if (thresholdValue != nullptr)
    {
        thresholdValue->setValueAsString ("-24");
        expectTrue (std::abs (p.state().getRawParameterValue ("b1_dynthresh")->load() + 24.0f) < 0.01f,
                    "accessible threshold reaches the processor");
        threshold.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        expectTrue (std::abs (p.state().getRawParameterValue ("b1_dynthresh")->load() + 23.0f) < 0.01f,
                    "threshold keyboard step changes one dB");
    }
    TA::openShape (ed);
    expectTrue (ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! TA::shapeOpen (ed),
                "Escape dismisses the shape picker");
    TA::openSlope (ed);
    expectTrue (ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! TA::slopeOpen (ed),
                "Escape dismisses the slope picker");
    for (const bool input : { false, true })
    {
        TA::select (ed, 0);
        auto& button = input ? TA::inputListenButton (ed) : TA::listenButton (ed);
        auto& band = input ? p.auditionBand : p.listenBand;
        for (const int key : { juce::KeyPress::spaceKey, juce::KeyPress::returnKey })
        {
            const bool handled = button.keyPressed (juce::KeyPress (key));
            expectTrue (handled && band.load() == 0,
                        "keyboard press begins momentary listening");
            button.keyStateChanged (false);
            expectTrue (band.load() == -1, "keyboard release ends momentary listening");
            button.keyPressed (juce::KeyPress (key));
            button.focusLost (juce::Component::focusChangedDirectly);
            expectTrue (band.load() == -1, "focus loss releases momentary listening");
        }
        button.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        button.setEnabled (false);
        expectTrue (band.load() == -1, "disabling a held listen control releases audio");
        expectTrue (! button.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)) && band.load() == -1,
                    "disabled listen controls ignore keyboard input");
        button.setEnabled (true);
        button.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        button.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        expectTrue (band.load() == -1, "Escape releases keyboard listening");
        button.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        button.setVisible (false);
        expectTrue (band.load() == -1, "hiding a held listen control releases audio");
        button.setVisible (true);
        auto* handler = button.getAccessibilityHandler();
        expectTrue (handler != nullptr, "listen control exposes accessibility actions");
        if (handler != nullptr)
        {
            handler->getActions().invoke (juce::AccessibilityActionType::press);
            expectTrue (band.load() == 0, "accessible activation starts listening");
            handler->getActions().invoke (juce::AccessibilityActionType::press);
            expectTrue (band.load() == -1, "second accessible activation stops listening");
        }
    }
}

void cacheChecks (const juce::File* directory = nullptr)
{
    std::puts ("disabled dynamics and silent analyzer work");
    auto save = [&] (RookEQEditor& ed, const juce::String& name)
    {
        if (directory == nullptr) return;
        juce::FileOutputStream stream (directory->getChildFile (name + ".png"));
        stream.setPosition (0); stream.truncate();
        const auto image = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        expectTrue (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream),
                    "cache render saved");
    };
    auto samePixels = [] (const juce::Image& a, const juce::Image& b)
    {
        if (a.getBounds() != b.getBounds()) return false;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y)) return false;
        return true;
    };
    for (auto shape : { rookeq::Shape::bell, rookeq::Shape::lowShelf,
                        rookeq::Shape::highShelf, rookeq::Shape::lowCut })
    {
        RookEQProcessor p;
        prepare (p);
        setParam (p, "b7_on", 0);
        setParam (p, "b7_shape", float (int (shape)));
        setParam (p, "b7_freq", 1000);
        setParam (p, "b7_gain", -6);
        setParam (p, "b7_dynon", 1);
        p.analyzerOn = 0;
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        TA::stop (ed); ed.setVisible (true); ed.setSize (1180, 620);
        TA::select (ed, 6);
        for (int tick = 0; tick < 80; ++tick) TA::tick (ed);
        expectTrue (! TA::liveDynamics (ed) && ! TA::rebuild (ed),
                    "disabled dynamics does not keep rebuilding the display");
        expectTrue (TA::previewBand (ed) == 6 && getParam (p, "b7_dynon") == 1,
                    "disabled band retains its preview and saved dynamics setting");
        const auto disabled = TA::curve (ed);
        if (shape == rookeq::Shape::bell) save (ed, "disabled-preview");
        setParam (p, "b7_dynon", 0); TA::tick (ed);
        expectTrue (samePixels (disabled, TA::curve (ed)),
                    "disabled dynamics leaves the static curve and selected preview unchanged");
        if (shape == rookeq::Shape::bell) save (ed, "static-preview");
        setParam (p, "b7_freq", 2300);
        expectTrue (TA::rebuild (ed) && ! TA::rebuild (ed),
                    "editing a disabled band refreshes the cache exactly once");
        expectTrue (! samePixels (disabled, TA::curve (ed)),
                    "edited disabled-band preview follows its frequency");
        setParam (p, "b7_on", 1); setParam (p, "b7_dynon", 1);
        TA::tick (ed);
        const bool capable = rookeq::shapeUsesGain (shape);
        expectTrue (TA::liveDynamics (ed) == capable && TA::rebuild (ed) == capable,
                    "re-enabling a capable band resumes live dynamics drawing");
        if (shape == rookeq::Shape::bell) save (ed, "enabled-dynamics");
        setParam (p, "b7_on", 0); TA::tick (ed);
        expectTrue (! TA::liveDynamics (ed) && ! TA::rebuild (ed) && getParam (p, "b7_dynon") == 1,
                    "turning a dynamic band off returns to cached drawing without changing its setting");
    }

    juce::String states;
    for (int source : { int (RookEQProcessor::AnalyzerSource::post), int (RookEQProcessor::AnalyzerSource::prePost) })
        for (int fft : { 0, 3 })
            for (int hold : { 0, 3 })
            {
                RookEQProcessor p;
                prepare (p);
                p.analyzerBlock = fft; p.analyzerSource = source;
                p.analyzerHold = 1; p.analyzerHoldTime = hold;
                p.analyzerSmooth = fft == 0 ? 0 : 3;
                std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
                auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
                TA::stop (ed); ed.setVisible (true); ed.setSize (1180, 620);
                std::vector<float> tone (rookeq::spectrum::kMaxSize);
                for (int i = 0; i < int (tone.size()); ++i) tone[size_t (i)] = 0.25f * std::sin (float (i) * 0.17f);
                const float* channels[] = { tone.data(), tone.data() };
                auto push = [&]
                {
                    p.postAnalyzerTap().push (channels, 2, int (tone.size()));
                    p.preAnalyzerTap().push (channels, 2, int (tone.size()));
                };
                push(); TA::updateAnalyzer (ed);
                const auto initial = TA::analyzerTrace (ed);
                for (int tick = 0; tick < 600; ++tick)
                {
                    TA::updateAnalyzer (ed);
                    if (directory != nullptr)
                        states << source << "," << fft << "," << hold << "," << tick << ","
                               << juce::String::toHexString (juce::int64 (TA::analyzerStateHash (ed))) << "\n";
                }
                expectTrue (TA::stalled (ed) && TA::analyzerTrace (ed) != initial,
                            "stalled input continues analyzer release rather than freezing the trace");
                if (source == int (RookEQProcessor::AnalyzerSource::post))
                {
                    TA::markFftWorkspace (ed); TA::updateAnalyzer (ed);
                    expectTrue (TA::fftWorkspaceUntouched (ed), "known-silent primary spectrum performs no FFT");
                }
                const auto trace = TA::analyzerTrace (ed), held = TA::analyzerHoldTrace (ed);
                TA::analyzerFreeze (ed, true);
                for (int tick = 0; tick < 8; ++tick) TA::updateAnalyzer (ed);
                expectTrue (TA::analyzerTrace (ed) == trace && TA::analyzerHoldTrace (ed) == held,
                            "Freeze still preserves trace and hold after a stall");
                TA::analyzerFreeze (ed, false);
                push(); TA::markFftWorkspace (ed); TA::updateAnalyzer (ed);
                expectTrue (! TA::stalled (ed) && ! TA::fftWorkspaceUntouched (ed)
                                && TA::analyzerTrace (ed) != trace,
                            "new input restarts the FFT and visible spectrum after a stall");
                const auto resumed = TA::analyzerTrace (ed);
                TA::analyzerBlock (ed, fft == 0 ? 3 : 0); TA::updateAnalyzer (ed);
                expectTrue (TA::analyzerHasFrame (ed) && TA::analyzerTrace (ed) != resumed,
                            "FFT size changes invalidate the resumed analyzer state");
                if (source == int (RookEQProcessor::AnalyzerSource::post) && fft == 3 && hold == 0)
                    save (ed, "analyzer-resumed");
            }
    if (directory != nullptr)
        expectTrue (directory->getChildFile ("analyzer-states.csv").replaceWithText (states),
                    "complete per-tick analyzer signatures saved");
}
void runtimeLayoutChecks (const juce::File* directory = nullptr)
{
    std::puts ("runtime theme, interface scale and host scale matrix");
    auto controlsIn = [] (juce::Component& root)
    {
        std::vector<juce::Component*> controls;
        const auto visit = [&] (auto&& self, juce::Component& c) -> void
        {
            if (! c.isVisible() || c.getLocalBounds().isEmpty()) return;
            if (dynamic_cast<juce::Button*> (&c) != nullptr
                || dynamic_cast<juce::Slider*> (&c) != nullptr
                || dynamic_cast<juce::ComboBox*> (&c) != nullptr)
                controls.push_back (&c);
            else
                for (auto* child : c.getChildren()) self (self, *child);
        };
        visit (visit, root);
        return controls;
    };
    auto values = [] (RookEQProcessor& p)
    {
        std::vector<float> result;
        for (auto* parameter : p.getParameters()) result.push_back (parameter->getValue());
        return result;
    };
    auto click = [] (juce::Component& wrapper, juce::Component& button)
    {
        const auto point = wrapper.getLocalPoint (&button, button.getLocalBounds().getCentre().toFloat());
        const auto event = eventAt (wrapper, point, 1).getEventRelativeTo (&button);
        button.mouseDown (event);
        button.mouseUp (event);
    };
    for (int theme = 0; theme < 5; ++theme)
    {
        auto processor = std::make_unique<RookEQProcessor>();
        auto& p = *processor;
        prepare (p);
        p.editorRangeStep.store (4);
        p.themeId.store (theme);
        for (int band = 0; band < 12; ++band)
        {
            const auto prefix = "b" + juce::String (band + 1) + "_";
            setParam (p, prefix + "on", 1.0f);
            setParam (p, prefix + "shape", float (int (rookeq::Shape::bell)));
            setParam (p, prefix + "freq", float (70.0 * std::pow (200.0, double (band) / 11.0)));
            setParam (p, prefix + "gain", band % 2 == 0 ? 6.0f : -5.0f);
            setParam (p, prefix + "dynon", band % 2 == 0 ? 1.0f : 0.0f);
        }
        juce::Component wrapper;
        wrapper.setVisible (true);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        wrapper.addAndMakeVisible (ed);
        pump (180);
        TA::stop (ed);
        for (int percent : { 75, 100, 125, 150, 175, 200 })
            for (const auto size : { juce::Point<int> (1040, 560), juce::Point<int> (1180, 620),
                                     juce::Point<int> (1800, 900) })
            {
                const float scale = float (percent) / 100.0f;
                const auto before = values (p);
                TA::selectScale (ed, percent);
                ed.setSize (juce::roundToInt (float (size.x) * scale),
                            juce::roundToInt (float (size.y) * scale));
                TA::select (ed, 0); TA::tick (ed);
                auto check = [&] (bool ok, const char* what)
                {
                    if (! ok) std::printf ("  theme=%d interface=%d logical=%dx%d\n", theme, percent, size.x, size.y);
                    expectTrue (ok, what);
                };
                check (values (p) == before, "layout and scale changes preserve every audio parameter");
                check (TA::meterRowsFit (ed), "peak readings fit above both faders and repaint at the selected scale");
                check (ed.getWidth() == juce::roundToInt (float (size.x) * scale)
                           && ed.getHeight() == juce::roundToInt (float (size.y) * scale)
                           && TA::plot (ed) == juce::Rectangle<int> (148, 70, size.x - 256, size.y - 249)
                           && TA::dashboardSymmetric (ed),
                       "requested size preserves the graph and mirrors the dashboard around Gain");
                const auto analyzer = TA::analyzerBounds (ed);
                check (analyzer.getWidth() == 220 && analyzer.getHeight() == 194
                           && analyzer.getY() == TA::plot (ed).getY()
                           && analyzer.getRight() == TA::plot (ed).getRight()
                           && TA::plot (ed).contains (analyzer),
                       "analyzer preferences stay inside the upper right of the graph");

                for (float hostScale : { 1.0f, 1.5f, 2.0f })
                {
                    ed.setScaleFactor (hostScale);
                    wrapper.setSize (juce::roundToInt (float (ed.getWidth()) * hostScale),
                                     juce::roundToInt (float (ed.getHeight()) * hostScale));
                    const auto geometry = ed.getBounds();
                    TA::hover (ed, 0); TA::tick (ed);
                    click (wrapper, TA::drawerButton (ed));
                    TA::tick (ed);
                    check (TA::dynamicsDrawerOpen (ed) && values (p) == before,
                           "a routed drawer click opens controls without changing sound");

                    const auto controls = controlsIn (ed);
                    bool contained = controls.size() >= 30, mapped = true, hit = true, separated = true;
                    for (auto* c : controls)
                    {
                        const auto inEditor = ed.getLocalArea (c, c->getLocalBounds());
                        auto* parent = c->getParentComponent();
                        contained = ed.getLocalBounds().contains (inEditor)
                            && parent->getLocalBounds().contains (parent->getLocalArea (c, c->getLocalBounds()))
                            && contained;
                        auto logical = c->getLocalBounds().getCentre().toFloat();
                        for (auto* node = c; node != &ed; node = node->getParentComponent())
                            logical += node->getPosition().toFloat();
                        const auto expected = logical * (scale * hostScale);
                        const auto actual = wrapper.getLocalPoint (c, c->getLocalBounds().getCentre().toFloat());
                        mapped = actual.getDistanceFrom (expected) < 0.1f && mapped;
                        for (const auto fraction : { juce::Point<float> (0.5f, 0.5f),
                                 juce::Point<float> (0.25f, 0.5f), juce::Point<float> (0.75f, 0.5f),
                                 juce::Point<float> (0.5f, 0.25f), juce::Point<float> (0.5f, 0.75f) })
                        {
                            const auto offset = juce::Point<float> (fraction.x * float (c->getWidth()),
                                fraction.y * float (c->getHeight())) - c->getLocalBounds().getCentre().toFloat();
                            auto* target = wrapper.getComponentAt (expected + offset * (scale * hostScale));
                            hit = (target == c || c->isParentOf (target)) && hit;
                        }
                        for (auto* sibling : controls)
                            if (sibling != c && sibling->getParentComponent() == c->getParentComponent())
                                separated = ! c->getBounds().intersects (sibling->getBounds()) && separated;
                    }
                    check (contained, "visible control rectangles stay inside both editor and immediate parent");
                    check (mapped && ed.getBounds() == geometry && TA::scalePercent (ed) == percent,
                           "host scale composes with interface scale without resizing its logical content");
                    check (hit, "five physical points per control route to its own component or text child");
                    check (separated && TA::dynamicsControlsFit (ed) && TA::dynReadoutsFit (ed),
                           "sibling controls and expanded dynamics readouts do not overlap");
                    bool cornerFound = false, cornerUnscaled = true;
                    for (auto* child : ed.getChildren())
                        if (dynamic_cast<juce::ResizableCornerComponent*> (child) != nullptr)
                        {
                            cornerFound = true;
                            cornerUnscaled = child->getTransform().isIdentity()
                                && child->getBounds().getBottomRight() == ed.getLocalBounds().getBottomRight();
                        }
                    check (cornerFound && cornerUnscaled, "resize corner stays unscaled at the physical window corner");

                    click (wrapper, TA::dynamicsPower (ed));
                    check (getParam (p, "b1_dynon") == 0.0f, "routed dynamics power click changes the selected band");
                    click (wrapper, TA::dynamicsPower (ed));
                    check (values (p) == before, "second power click restores the complete sound state");
                    auto& listen = TA::listenButton (ed);
                    const auto listenPoint = wrapper.getLocalPoint (&listen, listen.getLocalBounds().getCentre().toFloat());
                    const auto listenEvent = eventAt (wrapper, listenPoint, 1,
                        juce::ModifierKeys::leftButtonModifier).getEventRelativeTo (&listen);
                    TA::listenDown (ed, listenEvent);
                    check (p.listenBand.load() == 0, "scaled momentary listen event reaches the selected band");
                    TA::listenUp (ed, listenEvent);
                    check (p.listenBand.load() == -1, "scaled momentary listen release clears the request");

                    if (directory != nullptr && size.x == 1040 && hostScale == 1.0f)
                    {
                        for (int tick = 0; tick < 24; ++tick) TA::tick (ed);
                        const auto image = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
                        const auto name = "theme-" + juce::String (theme) + "-scale-" + juce::String (percent) + ".png";
                        juce::FileOutputStream stream (directory->getChildFile (name));
                        stream.setPosition (0); stream.truncate();
                        check (TA::tagVisible (ed) && TA::tagOpacity (ed) > 0.99f
                                   && image.getWidth() == ed.getWidth() && image.getHeight() == ed.getHeight()
                                   && stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream),
                               "fresh minimum-size render has the requested pixel dimensions");
                    }
                    click (wrapper, TA::drawerButton (ed));
                    TA::leaveCurve (ed); TA::tick (ed);
                    TA::gaugeReview (ed);
                    const auto start = TA::node (ed, 0);
                    const auto finish = start + juce::Point<float> (30.0f, -12.0f);
                    const auto down = eventAt (wrapper, start * (scale * hostScale), 1).getEventRelativeTo (&ed);
                    const auto drag = eventAt (wrapper, finish * (scale * hostScale), 1).getEventRelativeTo (&ed);
                    TA::down (ed, down); TA::drag (ed, drag); TA::up (ed, drag); TA::tick (ed);
                    check (TA::selectedBand (ed) == 0 && getParam (p, "b1_freq") > 70.5f
                               && TA::node (ed, 0).getDistanceFrom (finish) < 0.2f,
                           "scaled graph drag changes audio parameters and lands the node at the pointer");
                    setParam (p, "b1_freq", 70.0f); setParam (p, "b1_gain", 6.0f); TA::tick (ed);
                    check (values (p) == before, "graph drag leaves unrelated audio parameters untouched");
                }
            }
    }
}
void fontChecks()
{
    juce::SharedResourcePointer<rookeq::FontResources> resources;
    const auto face = rookeq::displayTypeface();
    expectTrue (face != nullptr && face->getName() == "Rook EQ FORGED"
                    && face == rookeq::numericTypeface(), "FORGED loads from embedded data and is shared");
    if (face == nullptr) return;
    bool covered = true;
    for (auto ch : juce::String ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .:+-/%dBFSHzkmsoct"))
        covered = covered && face->getNominalGlyphForCodepoint (ch).has_value();
    expectTrue (covered, "display text and numeric units have native glyphs without fallback");
    bool tabular = true;
    float advance = -1.0f;
    for (int digit = 0; digit < 10; ++digit)
    {
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText (rookeq::numericFont (14.0f), juce::String (digit), 0.0f, 0.0f);
        const float width = glyphs.getNumGlyphs() == 1 ? glyphs.getGlyph (0).getBounds().getWidth() : 0.0f;
        if (advance < 0.0f) advance = width;
        tabular = tabular && glyphs.getNumGlyphs() == 1 && std::abs (width - advance) < 0.0001f;
    }
    expectTrue (tabular && advance > 0.0f, "all ten digits retain equal advance widths");
    auto outline = [&] (char ch)
    {
        juce::Path path;
        if (auto glyph = face->getNominalGlyphForCodepoint (juce::juce_wchar (ch)))
            face->getOutlineForGlyph (int (*glyph), path);
        return path;
    };
    auto contains = [] (const juce::Path& path, float x, float y, float sourceLeft)
    {
        const auto bounds = path.getBounds();
        const float scale = bounds.getHeight() / 700.0f;
        return path.contains (bounds.getX() + (x - sourceLeft) * scale, bounds.getY() + y * scale);
    };
    const auto zero = outline ('0'), one = outline ('1');
    expectTrue (contains (zero, 210, 350, 0) && contains (zero, 350, 350, 0)
                    && contains (zero, 210, 550, 0) && ! contains (zero, 170, 350, 0)
                    && ! contains (zero, 390, 350, 0), "zero has a connected full-weight slash and two open counters");
    expectTrue (contains (one, 294, 650, 110) && ! contains (one, 200, 650, 110)
                    && ! contains (one, 400, 650, 110), "one has a slim stem without a bottom bar");
}

static bool finishCheck (rookeq::UpdateChecker& checker, juce::int64 now, int timeoutMs = 3000)
{
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    while (checker.busy() && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        juce::Thread::sleep (5);
        checker.poll (now);
    }
    return ! checker.busy();
}

void updateChecks()
{
    using Checker = rookeq::UpdateChecker;
    const auto release = [] (const juce::String& tag)
    {
        return "{\"tag_name\":\"" + tag + "\",\"draft\":false,\"prerelease\":false}";
    };
    expectTrue (Checker::stableVersion (release ("v1.10.0")) == "1.10.0"
                && Checker::isNewer ("1.10.0", "1.9.99") && Checker::isNewer ("2.0.0", "1.999.0")
                && Checker::isNewer ("1.3.1", "1.3.0") && ! Checker::isNewer ("1.3.0", "1.3.0")
                && ! Checker::isNewer ("1.2.9", "1.3.0"), "release versions compare numerically");
    for (auto tag : { "", "3.2.1", "v", "v1.2", "v1.2.3.4", "v.1.2", "v1.2.3-beta", "v01.2.3",
                      "v1.123456789.1", "v1.2.-3", "v1.2.3/path" })
        expectTrue (Checker::stableVersion (release (tag)).isEmpty(), "invalid release tag rejected");

    const auto newer = release ("v999.0.0");
    expectTrue (Checker::stableVersion (newer.replace ("false", "true")).isEmpty()
                && Checker::stableVersion (newer.replace ("\"draft\":false", "\"draft\":true")).isEmpty()
                && Checker::stableVersion (newer.replace ("\"prerelease\":false", "\"prerelease\":true")).isEmpty()
                && Checker::stableVersion (newer.replace ("false", "0")).isEmpty()
                && Checker::stableVersion ("{\"tag_name\":\"v999.0.0\"}").isEmpty()
                && Checker::stableVersion ("<html>").isEmpty()
                && Checker::stableVersion (newer + newer).isEmpty()
                && Checker::stableVersion (newer.dropLastCharacters (1) + ",\"x\":"
                    + juce::String::repeatedString ("[", 40) + "0" + juce::String::repeatedString ("]", 40) + "}").isEmpty()
                && Checker::stableVersion (newer + juce::String::repeatedString (" ", 131072)).isEmpty(),
                "drafts, previews, malformed and oversized responses cannot advertise an update");
    const auto url = Checker::releasePage();
    expectTrue (url.getScheme() == "https" && url.getDomain() == "github.com"
                && url.getSubPath() == "cwagoner78/RookEQ/releases/latest", "only the official release page opens");

    const juce::TemporaryFile settings (juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                       .getSiblingFile ("update-checks.updates"));
    const auto file = settings.getFile();
    const juce::int64 now = juce::Time::currentTimeMillis();
    constexpr juce::int64 week = 604800000;
    std::atomic<int> calls { 0 };
    auto success = [&] { ++calls; return newer; };
    Checker checker (file, success);
    checker.poll (now);
    expectTrue (! checker.weekly() && ! checker.busy() && ! file.exists() && calls == 0,
                "no preference means no automatic requests or writes");
    checker.checkNow();
    checker.checkNow();
    expectTrue (finishCheck (checker, now) && ! checker.failed() && calls == 1 && ! file.exists()
                && checker.available() == "999.0.0", "manual clicks coalesce and do not enable weekly checks");
    expectTrue (checker.setWeekly (true) && checker.weekly(), "weekly checks require an explicit choice");
    checker.poll (now);
    Checker peer (file, success);
    peer.poll (now);
    expectTrue (! peer.busy() && finishCheck (checker, now) && calls == 2,
                "separate instances share the weekly attempt");
    peer.poll (now + week - 1);
    expectTrue (peer.available() == "999.0.0" && ! peer.busy() && calls == 2,
                "the update notice survives a restart without a new request");
    Checker next (file, success);
    next.poll (now + week);
    expectTrue (finishCheck (next, now + week) && calls == 3, "a week makes another check due");
    Checker rewound (file, success);
    rewound.poll (now);
    expectTrue (! rewound.busy() && calls == 3, "clock rollback does not duplicate a weekly request");
    expectTrue (next.setWeekly (false) && ! checker.weekly() && next.available().isEmpty(),
                "disabling checks clears the automatic notice and opt-in");
    next.poll (now + week * 2);
    expectTrue (! next.busy() && calls == 3, "no checks after opt-out");
    expectTrue (file.replaceWithText ("weekly invalid -") && ! next.weekly(),
                "bad update preferences fail closed");
    Checker offline (file, [] { return juce::String(); });
    offline.checkNow();
    expectTrue (finishCheck (offline, now) && offline.failed() && offline.available().isEmpty(),
                "network failure is distinct from up to date");
    expectTrue (offline.setWeekly (true), "weekly opt-in can replace a malformed file");
    offline.poll (now);
    expectTrue (finishCheck (offline, now) && offline.failed(), "automatic failure completes silently");
    Checker retry (file, success);
    retry.poll (now + 60001);
    expectTrue (! retry.busy() && calls == 3, "a failed check does not cause repeated requests");
    expectTrue (retry.setWeekly (false), "clear weekly preference after failure");
    Checker current (file, [&] { return release ("v" JucePlugin_VersionString); });
    current.checkNow();
    expectTrue (finishCheck (current, now) && ! current.failed() && current.available().isEmpty(),
                "the installed version produces no notice");

    {
        juce::WaitableEvent fetching, respond;
        Checker contended (file, [&]
        {
            fetching.signal();
            return respond.wait (2000) ? newer : juce::String();
        });
        expectTrue (contended.setWeekly (true), "enable weekly checks before lock contention");
        contended.poll (now);
        juce::InterProcessLock other ("RookEQ-updates-" + juce::String::toHexString (file.getFullPathName().hashCode64()));
        const bool held = fetching.wait (2000) && other.enter (0);
        respond.signal();
        const bool waiting = ! finishCheck (contended, now, 40);
        if (held) other.exit();
        expectTrue (held && waiting && finishCheck (contended, now) && contended.available() == "999.0.0",
                    "a successful weekly check waits for a brief preference lock");
        Checker reopened (file, success);
        reopened.poll (now + 60001);
        expectTrue (! reopened.busy() && reopened.available() == "999.0.0" && calls == 3,
                    "the weekly notice survives contention and restart without another request");
        contended.poll (now + week);
        const bool optedOut = fetching.wait (2000) && reopened.setWeekly (false);
        respond.signal();
        expectTrue (optedOut && finishCheck (contended, now + week) && ! contended.weekly()
                    && contended.available().isEmpty(),
                    "another instance can opt out before the weekly response arrives");
    }

    RookEQProcessor first, second;
    prepare (first);
    expectTrue (&first.updateChecker() == &second.updateChecker(), "processor instances share a checker");
    std::unique_ptr<RookEQEditor> editor (TA::createEditor (first));
    TA::attachUpdates (*editor, checker);
    expectTrue (TA::updateVisible (*editor) && TA::updateFits (*editor),
                "a newer release exposes a link between the two rows of output controls");
    TA::attachUpdates (*editor, current);
    expectTrue (! TA::updateVisible (*editor), "the link stays hidden on the current release");

    juce::WaitableEvent started, stopped;
    const auto slow = [&]
    {
        started.signal();
        while (! juce::Thread::currentThreadShouldExit()) juce::Thread::sleep (2);
        stopped.signal();
        return newer;
    };
    {
        Checker stalled (file, slow);
        expectTrue (stalled.setWeekly (true), "enable weekly check for cancellation");
        stalled.poll (now);
        expectTrue (started.wait (2000), "the request starts on a worker");
        TA::attachUpdates (*editor, stalled);
        editor.reset();
        expectTrue (stalled.busy() && stalled.setWeekly (false) && finishCheck (stalled, now)
                    && stopped.wait (500) && stalled.available().isEmpty() && ! stalled.weekly(),
                    "editor closure is independent and opt-out cancels a pending check");
        expectTrue (stalled.setWeekly (true), "re-enable weekly checks for a pending request");
        stalled.poll (now);
        expectTrue (started.wait (2000) && stalled.setWeekly (false) && stalled.setWeekly (true)
                    && finishCheck (stalled, now) && stopped.wait (500) && stalled.available().isEmpty(),
                    "an off-on cycle cannot revive a canceled notice");
    }
    {
        Checker closing (file, slow);
        closing.checkNow();
        expectTrue (started.wait (2000), "pending request at shutdown");
    }
    expectTrue (stopped.wait (500), "the final owner joins the canceled worker");
}

void themePreferenceChecks()
{
    std::puts ("user theme persistence across editors and processes");
    struct Files
    {
        juce::File parent = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
        juce::File root = parent.getChildFile ("theme-checks-" + juce::Uuid().toString());
        ~Files() { if (root.isAChildOf (parent)) root.deleteRecursively(); }
    } files;
    expectTrue (files.root.createDirectory().wasOk(), "isolated preference directory exists");
    const auto settings = files.root.getChildFile ("Rook EQ.theme");
    const auto recent = files.root.getChildFile ("Rook EQ.settings");
    expectTrue (recent.replaceWithText ("recent preset sentinel"), "unrelated settings fixture exists");
    const auto values = [] (RookEQProcessor& p)
    {
        std::vector<float> result;
        for (auto* parameter : p.getParameters()) result.push_back (parameter->getValue());
        return result;
    };
    const auto child = [] (const char* action, const juce::File& file, int id)
    {
        juce::ChildProcess process;
        const juce::StringArray args { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName(),
            "--theme-preference-process", action, file.getFullPathName(), juce::String (id) };
        if (! process.start (args)) return false;
        if (! process.waitForProcessToFinish (10000)) { process.kill(); return false; }
        return process.getExitCode() == 0;
    };

    {
        RookEQProcessor first, second;
        prepare (first); prepare (second);
        first.themeId = 3; second.themeId = 1;
        const auto sound = values (first), otherSound = values (second);
        std::unique_ptr<RookEQEditor> a (TA::createEditor (first, settings));
        std::unique_ptr<RookEQEditor> b (TA::createEditor (second, settings));
        expectTrue (TA::selectedTheme (*a) == 3 && TA::selectedTheme (*b) == 1 && ! settings.exists(),
                    "without a preference, editors retain project themes without writing a default");
        TA::selectTheme (*a, 3);
        expectTrue (settings.loadFileAsString().trim() == "Ember",
                    "explicitly reselecting the current theme still saves the user choice");
        TA::pollTheme (*b);
        expectTrue (TA::selectedTheme (*b) == 3 && second.themeId.load() == 3,
                    "an already-open instance follows the saved user choice");
        TA::selectTheme (*b, 2);
        TA::pollTheme (*a);
        expectTrue (TA::selectedTheme (*a) == 2 && first.themeId.load() == 2
                        && settings.loadFileAsString().trim() == "Abyss",
                    "the last explicit choice wins without an older editor saving over it");
        expectTrue (values (first) == sound && values (second) == otherSound,
                    "theme selection and synchronization preserve every sound parameter");

        RookEQProcessor fresh;
        prepare (fresh);
        {
            std::unique_ptr<RookEQEditor> opened (TA::createEditor (fresh, settings));
            expectTrue (TA::selectedTheme (*opened) == 2 && fresh.themeId.load() == 2,
                        "a new instance uses the user choice before its first paint");
        }
        expectTrue (settings.loadFileAsString().trim() == "Abyss",
                    "closing an instance leaves the preference intact");

        RookEQProcessor saved;
        prepare (saved);
        saved.themeId = 4;
        setParam (saved, "b1_gain", 5.0f);
        juce::MemoryBlock state;
        saved.getStateInformation (state);
        fresh.setStateInformation (state.getData(), int (state.getSize()));
        {
            std::unique_ptr<RookEQEditor> reopened (TA::createEditor (fresh, settings));
            expectTrue (TA::selectedTheme (*reopened) == 2 && values (fresh) == values (saved),
                        "opening a recalled project uses the user theme and the complete saved sound");
        }
        first.setStateInformation (state.getData(), int (state.getSize()));
        TA::tick (*a);
        expectTrue (TA::selectedTheme (*a) == 2 && first.themeId.load() == 2
                        && values (first) == values (saved),
                    "live project recall restores sound while retaining the user theme");
        expectTrue (settings.loadFileAsString().trim() == "Abyss",
                    "project recall cannot overwrite the saved user choice");
        const auto preset = files.root.getChildFile ("appearance.rookeq");
        expectTrue (preset.replaceWithData (state.getData(), state.getSize()), "sound preset fixture saved");
        expectTrue (TA::loadPresetFile (*b, preset), "sound preset loads through the real editor path");
        TA::tick (*b);
        expectTrue (TA::selectedTheme (*b) == 2 && values (second) == values (saved)
                        && settings.loadFileAsString().trim() == "Abyss",
                    "sound preset loading retains the shared theme and recalls sound");

        const auto paletteBefore = a->createComponentSnapshot (a->getLocalBounds()).getPixelAt (300, 50);
        expectTrue (child ("write", settings, 4), "another process saves its explicit theme choice");
        TA::pollTheme (*a); TA::pollTheme (*b);
        expectTrue (TA::selectedTheme (*a) == 4 && TA::selectedTheme (*b) == 4,
                    "existing editors notice a choice made in another host process");
        const auto paletteAfter = a->createComponentSnapshot (a->getLocalBounds()).getPixelAt (300, 50);
        expectTrue (paletteAfter != paletteBefore
                        && paletteAfter == b->createComponentSnapshot (b->getLocalBounds()).getPixelAt (300, 50),
                    "a shared preference refreshes both editors' actual cached materials");
        expectTrue (settings.replaceWithText ("Unknown theme"), "invalid preference fixture saved");
        TA::pollTheme (*a);
        expectTrue (TA::selectedTheme (*a) == 4,
                    "a malformed preference cannot erase the current valid choice");
        fresh.themeId = 1;
        {
            std::unique_ptr<RookEQEditor> opened (TA::createEditor (fresh, settings));
            expectTrue (TA::selectedTheme (*opened) == 1,
                        "a new instance falls back to its project theme for an invalid preference");
        }
        TA::selectTheme (*b, 0);
        TA::pollTheme (*a);
        expectTrue (TA::selectedTheme (*a) == 0 && settings.loadFileAsString().trim() == "Gauge",
                    "an explicit choice repairs invalid preference content");
        expectTrue (recent.loadFileAsString() == "recent preset sentinel",
                    "theme persistence does not rewrite recent presets");
    }
    expectTrue (child ("read", settings, 0), "the preference survives all editors closing and a fresh process");
    const auto separate = files.root.getChildFile ("ROOKEQ_TEST.theme");
    expectTrue (child ("write", separate, 1) && TA::storedTheme (settings) == 0
                    && TA::storedTheme (separate) == 1,
                "separate product preference files do not interfere");
    expectTrue (settings.replaceWithText (juce::String::repeatedString ("x", 65))
                    && TA::storedTheme (settings) == -1,
                "oversized preference content is rejected");
    expectTrue (settings.replaceWithText ("\n") && TA::storedTheme (settings) == -1,
                "empty preference content is rejected");
    const auto blocked = files.root.getChildFile ("blocked");
    expectTrue (blocked.replaceWithText ("sentinel")
                    && ! TA::storeTheme (blocked.getChildFile ("choice.theme"), 2)
                    && blocked.loadFileAsString() == "sentinel",
                "an unwritable preference path reports failure without damaging existing data");
    expectTrue (! TA::storeTheme (separate, rookeq::kNumThemes)
                    && TA::storedTheme (separate) == 1,
                "an invalid choice cannot replace a saved preference");
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    if (argc == 2 && std::strcmp (argv[1], "--live-update-check") == 0)
    {
        const juce::TemporaryFile file (juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                        .getSiblingFile ("live-check.updates"));
        rookeq::UpdateChecker checker (file.getFile());
        checker.checkNow();
        const auto ok = finishCheck (checker, juce::Time::currentTimeMillis(), 12000) && ! checker.failed();
        std::printf ("Live update checks %s, newer release %s\n", ok ? "passed" : "failed",
                     checker.available().isNotEmpty() ? "yes" : "no");
        return ok ? 0 : 1;
    }
    if (argc == 2 && std::strcmp (argv[1], "--update-checks") == 0)
    {
        updateChecks();
        std::printf ("%d update checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp (argv[1], "--font-checks") == 0)
    {
        fontChecks();
        std::printf ("%d font checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc == 5 && std::strcmp (argv[1], "--theme-preference-process") == 0)
    {
        const juce::File settings (argv[3]);
        const int expected = std::atoi (argv[4]);
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<RookEQEditor> editor (TA::createEditor (p, settings));
        if (std::strcmp (argv[2], "write") == 0) TA::selectTheme (*editor, expected);
        return TA::selectedTheme (*editor) == expected && p.themeId.load() == expected
            && TA::storedTheme (settings) == expected ? 0 : 1;
    }
    if (argc == 2 && std::strcmp (argv[1], "--theme-preference-checks") == 0)
    {
        themePreferenceChecks();
        std::printf ("%d theme preference checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc >= 2 && std::strcmp (argv[1], "--graph-interaction-checks") == 0)
    {
        const juce::File directory (argc == 3 ? argv[2] : "");
        if (argc == 3 && ! directory.isDirectory()) return 2;
        graphInteractionChecks (argc == 3 ? &directory : nullptr);
        std::printf ("%d graph interaction checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp (argv[1], "--accessibility-checks") == 0)
    {
        accessibilityChecks();
        std::printf ("%d accessibility checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc >= 2 && std::strcmp (argv[1], "--diagnostic-checks") == 0)
    {
        const juce::File directory (argc == 3 ? argv[2] : "");
        if (argc == 3 && ! directory.isDirectory()) return 2;
        diagnosticEditorChecks (argc == 3 ? &directory : nullptr);
        std::printf ("%d diagnostic editor checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc >= 2 && std::strcmp (argv[1], "--runtime-layout-checks") == 0)
    {
        const juce::File directory (argc == 3 ? argv[2] : "");
        if (argc == 3 && ! directory.isDirectory()) return 2;
        runtimeLayoutChecks (argc == 3 ? &directory : nullptr);
        std::printf ("%d runtime layout checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc >= 2 && std::strcmp (argv[1], "--cache-checks") == 0)
    {
        const juce::File directory (argc == 3 ? argv[2] : "");
        if (argc == 3 && ! directory.isDirectory()) return 2;
        cacheChecks (argc == 3 ? &directory : nullptr);
        std::printf ("%d cache checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc >= 3 && std::strcmp (argv[1], "--fader-snapshots") == 0)
    {
        const juce::File directory (argv[2]);
        if (! directory.isDirectory()) return 2;
        RookEQProcessor p;
        prepare (p);
        p.themeId.store (argc >= 4 ? std::atoi (argv[3]) : 0);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        auto* gain = p.state().getParameter ("ingain");
        for (int scale : { 75, 100, 200 })
            for (float value : { gain->convertFrom0to1 (0.0f), -12.0f, 0.0f, gain->convertFrom0to1 (1.0f) })
            {
                setParam (p, "ingain", value);
                setParam (p, "outgain", value);
                TA::selectScale (ed, scale);
                p.inputLevels().bump (1, 0.0001f);
                p.outputLevels().bump (0, 1.25f);
                TA::tick (ed);
                const auto snapshot = ed.createComponentSnapshot (
                    ed.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
                const auto name = "faders-" + juce::String (scale) + "-" + juce::String (int (value));
                juce::FileOutputStream stream (directory.getChildFile (name + ".png"));
                stream.setPosition (0); stream.truncate();
                if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (snapshot, stream)) return 3;
                std::printf ("%s: %dx%d, input %.1f dB, output %.1f dB\n", name.toRawUTF8(),
                             snapshot.getWidth(), snapshot.getHeight(), value, value);
            }
        return 0;
    }
    if (argc >= 3 && std::strcmp (argv[1], "--dynamics-snapshots") == 0)
    {
        const juce::File directory (argv[2]);
        if (! directory.isDirectory()) return 2;
        const bool maxValues = argc >= 5 && std::strcmp (argv[4], "--max-values") == 0;
        for (bool sidechain : { false, true })
        {
            RookEQProcessor p;
            prepare (p);
            if (! sidechain)
            {
                auto layout = p.getBusesLayout();
                layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
                p.setBusesLayout (layout);
            }
            p.themeId.store (argc >= 4 ? std::atoi (argv[3]) : 0);
            twoBands (p);
            setParam (p, "b2_on", 0.0f);
            setParam (p, "b1_gain", 6.3f);
            setParam (p, "b1_dynon", 1.0f);
            setParam (p, "b1_dynext", 1.0f);
            setParam (p, "b1_dynthresh", maxValues ? -48.0f : -40.7f);
            setParam (p, "b1_dynattack", maxValues ? 200.0f : 20.0f);
            setParam (p, "b1_dynrelease", maxValues ? 1000.0f : 40.0f);
            std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
            auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
            ed.setVisible (true);
            ed.setSize (1180, 620);
            pump (120);
            juce::AudioBuffer<float> block (4, 256);
            juce::MidiBuffer midi;
            for (int pass = 0; pass < 40; ++pass)
            {
                block.clear();
                for (int sample = 0; sample < 256; ++sample)
                    for (int channel = 0; channel < 4; ++channel)
                        block.setSample (channel, sample, float (0.025 * std::sin (
                            2.0 * juce::MathConstants<double>::pi * 1000.0
                            * double (pass * 256 + sample) / 48000.0)));
                p.processBlock (block, midi);
            }
            TA::select (ed, 0);
            TA::hover (ed, 0);
            for (int tick = 0; tick < 18; ++tick) TA::tick (ed);
            {
                juce::FileOutputStream stream (directory.getChildFile ("collapsed-card.png"));
                stream.setPosition (0); stream.truncate();
                if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (TA::tagImage (ed, 1.0f), stream))
                    return 3;
            }
            TA::clickDynamicsDrawer (ed);
            for (int scale : { 75, 100, 200 })
            {
                TA::selectScale (ed, scale);
                for (int tick = 0; tick < 18; ++tick) TA::tick (ed);
                const auto prefix = juce::String (sidechain ? "sidechain-" : "internal-") + juce::String (scale);
                for (bool cardOnly : { false, true })
                {
                    const auto image = cardOnly ? TA::tagImage (ed, float (scale) / 100.0f)
                        : ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
                    juce::FileOutputStream stream (directory.getChildFile (prefix + (cardOnly ? "-card.png" : ".png")));
                    stream.setPosition (0); stream.truncate();
                    if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (image, stream)) return 3;
                }
                std::printf ("%s: card %s, readouts fit=%d\n", prefix.toRawUTF8(),
                             TA::tagBounds (ed).toString().toRawUTF8(), int (TA::dynReadoutsFit (ed)));
            }
        }
        return 0;
    }
    if (argc >= 3 && std::strcmp (argv[1], "--gauge-snapshot") == 0)
    {
        RookEQProcessor p;
        setParam (p, "linearPhase", 1);
        setParam (p, "saturationStyle", 2);
        setParam (p, "saturationDrive", 8.0f);
        prepare (p);
        p.themeId.store (argc >= 4 ? std::atoi (argv[3]) : 0);
        p.editorRangeStep.store (4);
        p.analyzerBlock.store (3);
        p.analyzerSmooth.store (0);
        p.analyzerHold.store (0);
        for (int band = 1; band <= 2; ++band)
        {
            const auto prefix = "b" + juce::String (band) + "_";
            setParam (p, prefix + "on", 1);
            setParam (p, prefix + "shape", float (int (rookeq::Shape::bell)));
            setParam (p, prefix + "freq", band == 1 ? 180.0f : 3800.0f);
            setParam (p, prefix + "gain", band == 1 ? 5.8f : -4.8f);
            setParam (p, prefix + "q", band == 1 ? 1.0f : 1.25f);
        }
        setParam (p, "b2_dynon", 1);
        setParam (p, "b2_dynthresh", -35.0f);
        setParam (p, "ingain", -2.1f);
        setParam (p, "outgain", -1.4f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        pump (180);
        ed.setSize (1180, 620);
        pump (120);
        juce::AudioBuffer<float> block (4, 256);
        juce::MidiBuffer midi;
        juce::Random random (0x47554745);
        double low = 0, mid = 0, smooth = 0, dcFirst = 0, dcSecond = 0;
        TA::select (ed, 1);
        for (int frame = 0; frame < 100; ++frame)
        {
            block.clear();
            for (int sample = 0; sample < 256; ++sample)
            {
                const double noise = 2.0 * random.nextDouble() - 1.0;
                mid += 0.18 * (noise - mid);
                smooth += 0.18 * (mid - smooth);
                low += 0.018 * (noise - low);
                const double coloured = 2.5 * (0.65 * low + 0.35 * smooth);
                dcFirst += 0.0105 * (coloured - dcFirst);
                const double highFirst = coloured - dcFirst;
                dcSecond += 0.0105 * (highFirst - dcSecond);
                const double signal = 1.4 * (highFirst - dcSecond);
                block.setSample (0, sample, float (signal));
                block.setSample (1, sample, float (signal * 1.12));
            }
            p.processBlock (block, midi);
            if (frame % 3 == 0) TA::tick (ed);
        }
        TA::select (ed, 1);
        TA::gaugeReview (ed);
        const int scale = argc >= 5 ? std::atoi (argv[4]) : 100;
        TA::selectScale (ed, scale);
        const auto image = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        juce::FileOutputStream stream { juce::File (argv[2]) };
        stream.setPosition (0); stream.truncate();
        if (! stream.openedOk() || image.getWidth() != 1180 * scale / 100 || image.getHeight() != 620 * scale / 100
            || ! juce::PNGImageFormat().writeImageToStream (image, stream)) return 3;
        std::printf ("%s: %dx%d real editor, live DSP/analyzer fixture.\n", rookeq::themeName (p.themeId.load()), image.getWidth(), image.getHeight());
        return 0;
    }
    if (argc == 2 && std::strcmp (argv[1], "--renderer-peers") == 0)
    {
       #if JUCE_WINDOWS
        juce::Component control;
        control.setSize (64, 64);
        control.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        const int controlEngine = control.getPeer()->getCurrentRenderingEngine();
        std::array<std::unique_ptr<RookEQProcessor>, 2> processors;
        std::array<std::unique_ptr<juce::AudioProcessorEditor>, 2> editors;
        std::array<std::unique_ptr<juce::Component>, 2> wrappers;
        for (int i = 0; i < 2; ++i)
        {
            processors[i] = std::make_unique<RookEQProcessor>();
            prepare (*processors[i]);
            twoBands (*processors[i]);
            editors[i].reset (TA::createEditor (*processors[i]));
            std::vector<float> values;
            for (auto* parameter : processors[i]->getParameters())
                values.push_back (parameter->getValue());
            wrappers[i] = std::make_unique<juce::Component>();
            auto& wrapper = *wrappers[i];
            wrapper.setSize (1180, 620);
            wrapper.addChildComponent (editors[i].get());
            for (int attach = 0; attach < 2; ++attach)
            {
                wrapper.addToDesktop (juce::ComponentPeer::windowIsTemporary);
                auto* peer = editors[i]->getPeer();
                expectTrue (peer != nullptr && peer == wrapper.getPeer(), "editor uses its wrapper peer");
                const auto engines = peer->getAvailableRenderingEngines();
                const auto selected = engines[peer->getCurrentRenderingEngine()];
                std::printf ("instance=%d attach=%d renderer=%s visible=%d\n", i + 1, attach,
                             selected.toRawUTF8(), int (wrapper.isShowing()));
                expectTrue (selected == "Software Renderer", "Windows editor selects software rendering on each attachment");
                expectTrue (! wrapper.isShowing(), "native peer check does not show a desktop window");
                expectTrue (control.getPeer()->getCurrentRenderingEngine() == controlEngine,
                            "editor attachment leaves an unrelated peer's renderer alone");
                size_t parameterIndex = 0;
                bool unchanged = true;
                for (auto* parameter : processors[i]->getParameters())
                    unchanged = (parameter->getValue() == values[parameterIndex++]) && unchanged;
                expectTrue (unchanged, "renderer attachment preserves every audio parameter");
                if (attach == 0) wrapper.removeFromDesktop();
            }
        }
        expectTrue (editors[0]->getPeer() != editors[1]->getPeer(), "the two editors own distinct native peers");
        for (auto& editor : editors) editor.reset();
        for (auto& wrapper : wrappers) wrapper.reset();
        control.removeFromDesktop();
        std::printf ("%d renderer checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
       #else
        return 77;
       #endif
    }
    if (argc == 3 && std::strcmp (argv[1], "--low-rate-snapshot") == 0)
    {
        const juce::File directory (argv[2]);
        if (! directory.isDirectory()) return 2;
        std::puts ("sr,shape,width,height,display_sr,requested_hz,node_x,plot_right,snapshot_mean_ms");
        for (double sr : { 16000.0, 32000.0, 48000.0 })
            for (auto shape : { rookeq::Shape::bell, rookeq::Shape::highCut })
            {
                RookEQProcessor p;
                prepare (p);
                p.releaseResources();
                p.setRateAndBufferSizeDetails (sr, 256);
                p.prepareToPlay (sr, 256);
                setParam (p, "b1_on", 1.0f);
                setParam (p, "b1_freq", 20000.0f);
                setParam (p, "b1_gain", 12.0f);
                setParam (p, "b1_q", 1.0f);
                setParam (p, "b1_shape", float (int (shape)));
                setParam (p, "b1_slope", 24.0f);
                std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
                auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
                ed.setVisible (true);
                pump (200);
                ed.setSize (1180, 620);
                TA::select (ed, 0);
                pump (120);
                juce::Image img;
                double elapsed = 0.0;
                for (int frame = 0; frame < 50; ++frame)
                {
                    const auto start = std::chrono::steady_clock::now();
                    img = ed.createComponentSnapshot (ed.getLocalBounds());
                    if (frame >= 10)
                        elapsed += std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
                }
                const auto file = directory.getChildFile (juce::String (int (sr)) + "-" + juce::String (int (shape)) + ".png");
                juce::FileOutputStream stream (file);
                stream.setPosition (0);
                stream.truncate();
                if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (img, stream)) return 3;
                std::printf ("%.0f,%d,%d,%d,%.0f,%.0f,%.6f,%d,%.9f\n", sr, int (shape), ed.getWidth(), ed.getHeight(),
                             TA::rate (ed), double (getParam (p, "b1_freq")), double (TA::node (ed, 0).x),
                             TA::plot (ed).getRight(), elapsed / 40.0);
            }
        return 0;
    }
    if (argc == 3 && std::strcmp (argv[1], "--hierarchy-snapshots") == 0)
    {
        const juce::File directory (argv[2]);
        if (! directory.isDirectory()) return 2;
        for (int theme = 0; theme < 5; ++theme)
        {
            RookEQProcessor p;
            prepare (p);
            twoBands (p);
            p.themeId.store (theme);
            setParam (p, "b1_dynon", 1.0f);
            setParam (p, "b1_dynthresh", -18.0f);
            setParam (p, "b1_dynattack", 0.1f);
            juce::AudioBuffer<float> block (4, 256);
            juce::MidiBuffer midi;
            for (int pass = 0; pass < 40; ++pass)
            {
                block.clear();
                for (int sample = 0; sample < block.getNumSamples(); ++sample)
                {
                    const auto phase = 2.0 * juce::MathConstants<double>::pi * 1000.0
                                     * double (pass * block.getNumSamples() + sample) / 48000.0;
                    const float value = float (0.5 * std::sin (phase));
                    block.setSample (0, sample, value);
                    block.setSample (1, sample, value);
                }
                p.processBlock (block, midi);
            }
            std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
            auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
            ed.setVisible (true);
            ed.setSize (1180, 620);
            pump (200);
            TA::select (ed, 0);
            TA::beginBandListen (ed);
            for (int tick = 0; tick < 18; ++tick) TA::tick (ed);
            TA::latchInputClip (ed);

            const auto image = ed.createComponentSnapshot (ed.getLocalBounds());
            const auto file = directory.getChildFile ("theme-" + juce::String (theme) + ".png");
            juce::FileOutputStream stream (file);
            stream.setPosition (0);
            stream.truncate();
            if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (image, stream))
                return 3;
            TA::endBandListen (ed);
        }
        return 0;
    }
    if (argc == 3 && std::strcmp (argv[1], "--dense-layout-snapshots") == 0)
    {
        const juce::File directory (argv[2]);
        if (! directory.isDirectory()) return 2;
        constexpr float frequencies[12] = {
            70.0f, 110.0f, 180.0f, 320.0f, 560.0f, 1000.0f,
            1000.0f, 1000.0f, 2400.0f, 4800.0f, 9000.0f, 15000.0f
        };
        constexpr float gains[12] = {
            6.0f, -5.0f, 4.0f, -7.0f, 5.0f, 8.0f,
            0.0f, -8.0f, 6.0f, -5.0f, 4.0f, -6.0f
        };
        for (int theme = 0; theme < 5; ++theme)
            for (const auto size : { juce::Point<int> (1040, 560), juce::Point<int> (1800, 900) })
            {
                RookEQProcessor p;
                prepare (p);
                p.themeId.store (theme);
                for (int band = 0; band < 12; ++band)
                {
                    const auto prefix = "b" + juce::String (band + 1) + "_";
                    setParam (p, prefix + "on", 1.0f);
                    setParam (p, prefix + "shape", float (int (rookeq::Shape::bell)));
                    setParam (p, prefix + "freq", frequencies[band]);
                    setParam (p, prefix + "gain", gains[band]);
                    setParam (p, prefix + "q", band >= 5 && band <= 7 ? 3.0f : 1.0f);
                    setParam (p, prefix + "dynon", band % 2 == 0 ? 1.0f : 0.0f);
                }

                std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
                auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
                ed.setVisible (true);
                pump (200);
                ed.setSize (size.x, size.y);
                pump (120);
                TA::hover (ed, 6);
                TA::select (ed, 6);
                TA::clickDynamicsDrawer (ed);
                for (int tick = 0; tick < 18; ++tick)
                    TA::tick (ed);

                const auto image = ed.createComponentSnapshot (ed.getLocalBounds());
                const auto file = directory.getChildFile (
                    "theme-" + juce::String (theme) + "-" + juce::String (size.x) + "x"
                    + juce::String (size.y) + ".png");
                juce::FileOutputStream stream (file);
                stream.setPosition (0);
                stream.truncate();
                if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (image, stream))
                    return 3;
            }
        return 0;
    }
    std::printf ("Rook EQ editor checks - headless.\n\n");
    fontChecks();
    meterReadoutChecks();
    updateChecks();
    themePreferenceChecks();
    cacheChecks();
    graphInteractionChecks();
    runtimeLayoutChecks();

    {
        std::puts ("Isolated console theme switching and fixed brand colour");
        RookEQProcessor p, other;
        prepare (p); prepare (other);
        twoBands (p); twoBands (other);
        p.themeId.store (0); other.themeId.store (2);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p)), second (TA::createEditor (other));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        auto& independent = *dynamic_cast<RookEQEditor*> (second.get());
        ed.setVisible (true); independent.setVisible (true);
        ed.setSize (1180, 620); independent.setSize (1180, 620);
        pump (160);
        TA::select (ed, 0); TA::tick (ed);
        const auto plot = TA::plot (ed);
        const auto node = TA::node (ed, 0);
        const auto panel = TA::bandPanelBounds (ed);
        std::vector<float> values;
        for (auto* parameter : p.getParameters()) values.push_back (parameter->getValue());
        const auto otherBefore = independent.createComponentSnapshot (independent.getLocalBounds());
        auto previous = ed.createComponentSnapshot (ed.getLocalBounds()).getPixelAt (300, 50);
        for (int theme : { 1, 2, 3, 4, 0 })
        {
            TA::selectTheme (ed, theme);
            TA::tick (ed);
            const auto image = ed.createComponentSnapshot (ed.getLocalBounds());
            expectTrue (image.getPixelAt (300, 50) != previous,
                        "theme switch refreshes the cached chassis at the same editor size");
            previous = image.getPixelAt (300, 50);
            expectTrue (TA::plot (ed) == plot && TA::node (ed, 0).getDistanceFrom (node) < 0.01f
                            && TA::bandPanelBounds (ed) == panel,
                        "theme switch preserves graph, node and control geometry");
            int logoRed = 0, suffixAccent = 0;
            for (int y = 14; y < 48; ++y)
                for (int x = 29; x < 54; ++x)
                    if (image.getPixelAt (x, y) == juce::Colour (rookeq::kBrandRedArgb)) ++logoRed;
            for (int y = 20; y < 44; ++y)
                for (int x = 190; x < 230; ++x)
                    if (image.getPixelAt (x, y) == rookeq::themeById (theme).accent) ++suffixAccent;
            expectTrue (logoRed >= 25 && suffixAccent >= 25,
                        "rendered rook stays brand red while EQ follows the theme accent");
            bool unchanged = true;
            size_t index = 0;
            for (auto* parameter : p.getParameters())
                unchanged = (parameter->getValue() == values[index++]) && unchanged;
            expectTrue (unchanged, "theme switch preserves every audio parameter");
            const auto otherAfter = independent.createComponentSnapshot (independent.getLocalBounds());
            expectTrue (otherAfter.getPixelAt (300, 50) == otherBefore.getPixelAt (300, 50)
                            && other.themeId.load() == 2,
                        "isolated fixtures do not read or change real user preferences");
        }
    }

    {
        std::puts ("Gauge visual coordinate and state contract");
        RookEQProcessor p;
        prepare (p);
        p.editorRangeStep.store (4);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        pump (160);
        ed.setSize (1180, 620);
        const juce::Point<float> sixDbAt180Hz (424.71625f, 144.2f);
        TA::down (ed, eventAt (ed, sixDbAt180Hz, 1));
        TA::up (ed, eventAt (ed, sixDbAt180Hz, 1));
        TA::tick (ed);
        expectTrue (std::abs (getParam (p, "b1_freq") - 180.0f) < 0.1f
                        && std::abs (getParam (p, "b1_gain") - 6.0f) < 0.01f
                        && TA::node (ed, 0).getDistanceFrom (sixDbAt180Hz) < 0.1f,
                    "Gauge click, parameter and painted node agree at an independently measured coordinate");
        juce::MemoryBlock state;
        p.getStateInformation (state);
        RookEQProcessor restored;
        restored.setStateInformation (state.getData(), int (state.getSize()));
        expectTrue (restored.editorRangeStep.load() == 4
                        && getParam (restored, "b1_freq") == getParam (p, "b1_freq")
                        && getParam (restored, "b1_gain") == getParam (p, "b1_gain"),
                    "the appended 18 dB view restores alongside unchanged audio parameter values");
    }

    {
        std::printf ("paint and timer\n");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        std::unique_ptr<juce::AudioProcessorEditor> ed (TA::createEditor (p));
        ed->setVisible (true);
        pump (200);
        bool painted = true;
        for (auto size : { juce::Point<int> (1040, 560), juce::Point<int> (2400, 1300) })
        {
            ed->setSize (size.x, size.y);
            pump (120);
            const auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            std::printf ("  asked %d x %d, editor %d x %d, snapshot %d x %d\n", size.x, size.y,
                         ed->getWidth(), ed->getHeight(), img.getWidth(), img.getHeight());
            painted = painted && img.isValid() && img.getWidth() == ed->getWidth()
                    && ed->getWidth() > 0;
        }
        expectTrue (painted, "the editor paints at its minimum and at a large size");
    }

    {
        std::puts ("independent interface scaling");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        TA::tick (ed);
        const auto curveAt100 = TA::plot (ed);
        const auto themeAt100 = TA::themeBounds (ed);

        expectTrue (TA::scaleChoiceCount (ed) == 6 && TA::scalePercent (ed) == 100,
                    "the scale control offers the six supported sizes and defaults to 100 percent");
        TA::selectScale (ed, 150);
        expectTrue (ed.getWidth() == 1770 && ed.getHeight() == 930
                        && TA::plot (ed) == curveAt100,
                    "150 percent enlarges the window while preserving logical layout geometry");
        expectTrue (std::abs (TA::themeTransformScale (ed) - 1.5f) < 0.001f
                        && TA::themeBounds (ed) == themeAt100,
                    "interface scaling enlarges child controls rather than only the graph");

        ed.setSize (1920, 930);
        expectTrue (TA::plot (ed).getWidth() == curveAt100.getWidth() + 100
                        && TA::themeBounds (ed) == themeAt100,
                    "window resizing still grows the graph independently at 150 percent");

        TA::tick (ed);
        const auto physicalNode = TA::node (ed, 0) * 1.5f;
        TA::down (ed, eventAt (ed, physicalNode, 1));
        TA::up (ed, eventAt (ed, physicalNode, 1));
        expectTrue (TA::selectedBand (ed) == 0,
                    "physical pointer coordinates map back to the scaled graph");

        juce::MemoryBlock state;
        p.getStateInformation (state);
        RookEQProcessor restored;
        restored.setStateInformation (state.getData(), int (state.getSize()));
        expectTrue (restored.editorScalePercent.load() == 150,
                    "session state restores interface scale independently of sound settings");
    }

    {
        std::puts ("placement semantics");
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        expectTrue (TA::placementModeLabelsAreSemantic (ed),
                    "placement controls label LR, Mid and Side without relying on palette colour");
    }

    {
        std::puts ("small-text readability");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        setParam (p, "b1_dynon", 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1040, 560);
        TA::select (ed, 0);
        TA::hover (ed, 0);
        TA::tick (ed);
        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);

        expectTrue (TA::rangeTextFits (ed),
                    "the minimum-size range selector fits its widest value and arrow");
        expectTrue (TA::controlCaptionsReadable (ed),
                    "panel and dynamics captions use readable sizes and themed contrast");
        expectTrue (TA::sliderTextBoxHeight (TA::panelFreq (ed)) >= 16
                        && TA::sliderTextBoxHeight (TA::dynAttack (ed)) >= 15,
                    "compact parameter values receive taller text boxes");
        expectTrue (TA::gridLabelAlpha (ed) >= 0.49f,
                    "axis labels retain visible contrast in every theme");
    }

    {
        std::printf ("double-click resets\n");
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());

        struct K { juce::Slider& s; const char* id; };
        const K knobs[] = { { TA::panelGain (ed), "gain" }, { TA::panelQ (ed), "q" },
                            { TA::dynAttack (ed), "dynattack" }, { TA::dynRelease (ed), "dynrelease" } };
        for (const auto& k : knobs)
        {
            bool shared = true;
            for (int b = 2; b <= 12; ++b)
                shared = shared && defaultOf (p, "b" + juce::String (b) + "_" + k.id)
                                       == defaultOf (p, juce::String ("b1_") + k.id);
            const bool resets = k.s.isDoubleClickReturnEnabled()
                             && std::abs (k.s.getDoubleClickReturnValue()
                                          - double (defaultOf (p, juce::String ("b1_") + k.id))) < 1.0e-4;
            std::printf ("  %-10s resets to %.4f (default %.4f), shared by all bands: %s\n",
                         k.id, k.s.getDoubleClickReturnValue(),
                         double (defaultOf (p, juce::String ("b1_") + k.id)), shared ? "yes" : "no");
            expectTrue (shared, "a reset value is shared by every band");
            expectTrue (resets, "a knob's double-click resets to its parameter's default");
        }
        expectTrue (! TA::panelFreq (ed).isDoubleClickReturnEnabled(),
                    "frequency has no single reset value, so double-click is off");
    }

    {
        std::printf ("panel keyboard order\n");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        TA::select (ed, 0);

        expectTrue (TA::panelFreq (ed).getExplicitFocusOrder()
                            < TA::panelGain (ed).getExplicitFocusOrder(),
                    "Frequency precedes Gain in the panel focus order");
        expectTrue (TA::panelGain (ed).getExplicitFocusOrder()
                            < TA::panelQ (ed).getExplicitFocusOrder(),
                    "Gain precedes Q in the panel focus order");
        expectTrue (TA::panelQ (ed).getExplicitFocusOrder()
                            < TA::panelMode (ed).getExplicitFocusOrder()
                        && TA::panelMode (ed).getExplicitFocusOrder()
                            < TA::panelSlope (ed).getExplicitFocusOrder(),
                    "Q continues to Mode and Slope in visual order");

        setParam (p, "b1_shape", float (int (rookeq::Shape::lowCut)));
        TA::tick (ed);
        expectTrue (! TA::panelGain (ed).isEnabled()
                        && ! TA::panelGain (ed).getWantsKeyboardFocus()
                        && TA::panelQ (ed).isEnabled()
                        && TA::panelSlope (ed).isEnabled(),
                    "Tab skips dim Gain while retaining Q and Slope for a cut filter");
    }

    {
        std::printf ("shape icon names and hints\n");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        TA::select (ed, 0);

        const char* const names[] = { "Bell", "Low Shelf", "High Shelf", "Tilt Shelf",
                                      "Notch", "Band Pass", "Low Cut", "High Cut" };
        const char* const hints[] = {
            "Boosts or cuts around the selected frequency",
            "Boosts or cuts frequencies below the selected frequency",
            "Boosts or cuts frequencies above the selected frequency",
            "Tilts low and high frequencies in opposite directions around the selected frequency",
            "Removes a narrow range around the selected frequency",
            "Keeps a range around the selected frequency and removes frequencies outside it",
            "Removes frequencies below the selected frequency",
            "Removes frequencies above the selected frequency"
        };

        for (int shape = 0; shape < 8; ++shape)
        {
            auto* pickerButton = TA::shapePickerButton (ed, shape);
            expectTrue (pickerButton != nullptr
                            && pickerButton->getTitle() == names[shape]
                            && pickerButton->getTooltip() == juce::String (names[shape]) + ": " + hints[shape],
                        "every shape picker icon has its canonical name and hint");

            setParam (p, "b1_shape", float (shape));
            TA::tick (ed);
            expectTrue (TA::panelShapeTitle (ed) == "Filter type: " + juce::String (names[shape])
                            && TA::panelShapeTooltip (ed).contains (hints[shape]),
                        "the current-shape icon names and explains the selected filter");
        }
    }

    {
        std::printf ("wheel over a hidden band\n");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        pump (120);

        juce::MouseWheelDetails up {};
        up.deltaY = 1.0f;

        TA::hover (ed, 0);
        const float q0 = getParam (p, "b1_q");
        TA::wheel (ed, eventAt (ed, TA::node (ed, 0), 0), up);
        const float q1 = getParam (p, "b1_q");
        expectTrue (q1 > q0, "the wheel moves Q on a band that is showing");

        setParam (p, "b1_place", 2.0f);
        pump (120);
        const bool hidden = ! TA::live (ed, 0);
        TA::hover (ed, 0);
        TA::wheel (ed, eventAt (ed, TA::node (ed, 0), 0), up);
        std::printf ("  shown: Q %.4f -> %.4f; hidden (%s): Q -> %.4f\n",
                     q0, q1, hidden ? "yes" : "no", getParam (p, "b1_q"));
        expectTrue (hidden, "a Side band is hidden in the LR view");
        expectTrue (getParam (p, "b1_q") == q1, "the wheel leaves a hidden band alone");
    }

    {
        std::printf ("double-click on a node\n");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        pump (120);

        auto doubleClick = [&] (int band)
        {
            const auto pos = TA::node (ed, band);
            TA::down (ed, eventAt (ed, pos, 2));
            TA::up (ed, eventAt (ed, pos, 2));
            pump (40);
        };

        const float cutFreq = getParam (p, "b2_freq"), bellFreq = getParam (p, "b1_freq");
        doubleClick (1);
        const float cutGain = getParam (p, "b2_gain");
        doubleClick (0);
        const float bellGain = getParam (p, "b1_gain");
        std::printf ("  cut gain 5 -> %.2f, bell gain 6 -> %.2f\n", cutGain, bellGain);
        expectTrue (cutGain == 5.0f, "double-click on a cut leaves its gain alone");
        expectTrue (bellGain == 0.0f, "double-click on a bell resets its gain");
        expectTrue (getParam (p, "b1_freq") == bellFreq && getParam (p, "b2_freq") == cutFreq,
                    "double-click on a node leaves its frequency where it was");
    }

    {
        std::printf ("open and close\n");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        for (int i = 0; i < 5; ++i)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (TA::createEditor (p));
            ed->setVisible (true);
            pump (30);
        }
        std::printf ("  five open/close cycles completed\n");
    }

    {
        std::puts ("analyzer source selection and freeze");
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setSize (1180, 620);
        TA::analyzerOn (ed, true);

        std::vector<float> quiet (rookeq::spectrum::kMaxSize);
        std::vector<float> loud (rookeq::spectrum::kMaxSize);
        for (int i = 0; i < rookeq::spectrum::kMaxSize; ++i)
        {
            quiet[size_t (i)] = 0.01f * std::sin (float (i) * 0.17f);
            loud[size_t (i)] = 0.5f * std::sin (float (i) * 0.17f);
        }
        const float* quietChannels[] = { quiet.data(), quiet.data() };
        const float* loudChannels[] = { loud.data(), loud.data() };

        TA::analyzerSource (ed, int (RookEQProcessor::AnalyzerSource::post));
        p.postAnalyzerTap().push (quietChannels, 2, rookeq::spectrum::kMaxSize);
        TA::updateAnalyzer (ed);
        const auto beforeFreeze = TA::analyzerTrace (ed);
        expectTrue (TA::analyzerHasFrame (ed), "Post source produces a visible analyzer frame");

        TA::analyzerFreeze (ed, true);
        p.postAnalyzerTap().push (loudChannels, 2, rookeq::spectrum::kMaxSize);
        TA::updateAnalyzer (ed);
        expectTrue (TA::analyzerTrace (ed) == beforeFreeze,
                    "Freeze preserves the complete visible analyzer trace");

        TA::analyzerFreeze (ed, false);
        TA::updateAnalyzer (ed);
        const auto afterFreeze = TA::analyzerTrace (ed);
        expectTrue (*std::max_element (afterFreeze.begin(), afterFreeze.end())
                        > *std::max_element (beforeFreeze.begin(), beforeFreeze.end()) + 1.0,
                    "unfreezing resumes the selected source");

        TA::analyzerSource (ed, int (RookEQProcessor::AnalyzerSource::prePost));
        p.preAnalyzerTap().push (loudChannels, 2, rookeq::spectrum::kMaxSize);
        p.postAnalyzerTap().push (quietChannels, 2, rookeq::spectrum::kMaxSize);
        TA::updateAnalyzer (ed);
        expectTrue (TA::analyzerHasFrame (ed) && TA::analyzerCompareHasFrame (ed),
                    "Pre + Post produces both visible traces");

        TA::analyzerFreeze (ed, true);
        TA::analyzerSource (ed, int (RookEQProcessor::AnalyzerSource::pre));
        expectTrue (! TA::analyzerFrozen (ed), "changing source releases Freeze");
    }

    {
        std::puts ("sidechain connection and signal status");
        expectTrue (rookeq::routing::reaperReceiveFeedsSidechain (0, 2),
                    "a stereo receive on channels 3/4 feeds the sidechain");
        expectTrue (rookeq::routing::reaperReceiveFeedsSidechain (1 << 10, 3),
                    "a mono receive on channel 4 feeds the sidechain");
        expectTrue (rookeq::routing::reaperReceiveFeedsSidechain (2 << 10, 0),
                    "a four-channel receive spanning 1-4 feeds the sidechain");
        expectTrue (! rookeq::routing::reaperReceiveFeedsSidechain (-1, 2)
                        && ! rookeq::routing::reaperReceiveFeedsSidechain (0, 0)
                        && ! rookeq::routing::reaperReceiveFeedsSidechain (0, 4),
                    "disabled and non-overlapping receives do not feed the sidechain");
        auto processor = std::make_unique<RookEQProcessor>();
        auto& p = *processor;
        prepare (p);
        twoBands (p);
        setParam (p, "b1_dynon", 1.0f);
        setParam (p, "b1_dynext", 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        pump (120);
        TA::hover (ed, 0);
        TA::select (ed, 0);
        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        expectTrue (TA::sidechainControlsVisible (ed) && TA::sidechainControlsDisabled (ed)
                        && TA::sidechainText (ed) == "SC",
                    "an unavailable sidechain retains disabled SC and IN controls");

        juce::AudioBuffer<float> block (4, 256);
        juce::MidiBuffer midi;
        block.clear();
        p.processBlock (block, midi);
        TA::select (ed, 0);
        expectTrue (TA::sidechainControlsVisible (ed)
                        && TA::sidechainControlsEnabled (ed)
                        && TA::sidechainText (ed) == "SC"
                        && TA::sidechainTooltip (ed).containsIgnoreCase ("no signal"),
                    "an available silent sidechain shows compact controls and status tooltip");

        block.clear();
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            block.setSample (2, i, 0.5f);
            block.setSample (3, i, -0.25f);
        }
        p.processBlock (block, midi);
        TA::select (ed, 0);
        expectTrue (TA::sidechainTooltip (ed).contains ("-6.0 dBFS"),
                    "a live external detector reports its sidechain peak in the tooltip");
        expectTrue (TA::sidechainSelected (ed),
                    "status text does not replace the external detector selection state");
        expectTrue (TA::dynamicsControlSpan (ed) == 120 && TA::dynamicsControlsFit (ed),
                    "equal power, SC and IN controls sit below the header and above the knobs");

        p.auditionBand.store (0, std::memory_order_relaxed);
        juce::AudioProcessor::BusesLayout noSidechain;
        noSidechain.inputBuses.add (juce::AudioChannelSet::stereo());
        noSidechain.inputBuses.add (juce::AudioChannelSet::disabled());
        noSidechain.outputBuses.add (juce::AudioChannelSet::stereo());
        p.setBusesLayout (noSidechain);
        TA::tick (ed);
        expectTrue (TA::sidechainControlsVisible (ed) && TA::sidechainControlsDisabled (ed)
                        && TA::sidechainText (ed) == "SC",
                    "removing sidechain routing immediately disables SC controls without relabeling them");
        expectTrue (p.auditionBand.load (std::memory_order_relaxed) < 0,
                    "removing sidechain routing cancels unavailable detector audition");
    }

    {
        std::puts ("dynamics maximum, current and threshold readouts");
        auto processor = std::make_unique<RookEQProcessor>();
        auto& p = *processor;
        prepare (p);
        twoBands (p);
        setParam (p, "b1_dynon", 1.0f);
        setParam (p, "b1_dynthresh", -18.0f);
        setParam (p, "b1_dynattack", 0.1f);

        juce::AudioBuffer<float> block (4, 256);
        juce::MidiBuffer midi;
        for (int pass = 0; pass < 40; ++pass)
        {
            block.clear();
            for (int sample = 0; sample < block.getNumSamples(); ++sample)
            {
                const auto phase = 2.0 * juce::MathConstants<double>::pi * 1000.0
                                 * double (pass * block.getNumSamples() + sample) / 48000.0;
                const float value = float (0.5 * std::sin (phase));
                block.setSample (0, sample, value);
                block.setSample (1, sample, value);
            }
            p.processBlock (block, midi);
        }

        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        pump (120);
        TA::hover (ed, 0);
        TA::select (ed, 0);
        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);

        const auto expectedNow = "Now " + juce::String (
            rookeq::format::signedDecibels (p.liveDynamicOffsetDb (0))) + " dB";
        std::printf ("  max=[%s] now=[%s] threshold=[%s] live=%.3f\n",
                     TA::dynMaxText (ed).toRawUTF8(), TA::dynNowText (ed).toRawUTF8(),
                     TA::dynThresholdText (ed).toRawUTF8(), p.liveDynamicOffsetDb (0));
        expectTrue (TA::dynMaxText (ed) == "Max +6.0 dB",
                    "configured dynamic maximum has a signed dB readout");
        expectTrue (p.liveDynamicOffsetDb (0) > 1.0f && TA::dynNowText (ed) == expectedNow,
                    "current dynamic gain reports the live processor value in dB");
        expectTrue (TA::dynThresholdText (ed) == "Threshold -18.0 dBFS",
                    "threshold names its detector unit as dBFS");
        expectTrue (TA::dynReadoutsFit (ed),
                    "all three dynamics readouts fit without overlapping the knobs");

        setParam (p, "bypass", 1.0f);
        TA::select (ed, 0);
        expectTrue (TA::dynNowText (ed) == "Now inactive",
                    "bypass replaces the stale current value with an explicit inactive state");
    }

    {
        std::puts ("transient dynamics drawer and independent on control");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        setParam (p, "b1_dynon", 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        TA::hover (ed, 0);
        TA::tick (ed);
        expectTrue (TA::collapsedHeaderFits (ed),
                    "the collapsed tag header stays inside its painted outline");

        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        expectTrue (TA::dynamicsDrawerOpen (ed) && TA::dynamicsOnVisible (ed),
                    "the dynamics glyph opens a drawer containing its ON control");
        expectTrue (TA::compactHeaderAligned (ed),
                    "the expanded drawer keeps compact aligned header controls");

        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        expectTrue (! TA::dynamicsDrawerOpen (ed) && getParam (p, "b1_dynon") > 0.5f,
                    "closing the dynamics drawer leaves processing enabled");

        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        TA::leaveCurve (ed);
        for (int i = 0; i < 60; ++i)
            TA::tick (ed);
        expectTrue (! TA::tagVisible (ed) && getParam (p, "b1_dynon") > 0.5f,
                    "the dynamics drawer disappears after hover leaves without disabling processing");

        TA::hover (ed, 0);
        TA::tick (ed);
        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        const auto selectSecond = eventAt (ed, TA::node (ed, 1), 1);
        TA::down (ed, selectSecond);
        TA::up (ed, selectSecond);
        TA::tick (ed);
        expectTrue (TA::selectedBand (ed) == 1 && getParam (p, "b1_dynon") > 0.5f,
                    "another band remains selectable while dynamics is enabled");

        TA::hover (ed, 0);
        TA::tick (ed);
        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        TA::clickDynamicsOn (ed);
        expectTrue (getParam (p, "b1_dynon") < 0.5f,
                    "the drawer ON control remains the explicit dynamics bypass");
    }

    {
        std::puts ("band listen preserves dynamics drawer vertical placement");
        RookEQProcessor p;
        prepare (p);
        twoBands (p);
        setParam (p, "b1_dynon", 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        TA::hover (ed, 0);
        TA::tick (ed);
        TA::clickDynamicsDrawer (ed);
        TA::tick (ed);
        const auto before = TA::tagBounds (ed);

        TA::beginBandListen (ed);
        setParam (p, "b1_freq", 5000.0f);
        TA::tick (ed);
        const auto during = TA::tagBounds (ed);
        expectTrue (during.getY() == before.getY() && during.getX() != before.getX(),
                    "band listen follows frequency horizontally without a vertical snap");

        TA::endBandListen (ed);
        TA::tick (ed);
        expectTrue (TA::tagBounds (ed).getY() == before.getY(),
                    "releasing band listen preserves the locked drawer height");
    }

    {
        std::puts ("preset modified-state feedback");
        RookEQProcessor p;
        prepare (p);
        p.markPresetReference ("Clean Fixture");
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1040, 560);
        TA::tick (ed);

        expectTrue (TA::presetName (ed) == "Clean Fixture" && ! TA::presetModified (ed),
                    "a newly loaded or saved preset starts clean");
        setParam (p, "b1_gain", 5.0f);
        TA::tick (ed);
        expectTrue (TA::presetModified (ed),
                    "a sound parameter change marks the preset modified");
        setParam (p, "b1_gain", 0.0f);
        TA::tick (ed);
        expectTrue (! TA::presetModified (ed),
                    "returning every sound parameter to the reference clears modified");

        p.analyzerOn = 0;
        p.themeId = 3;
        TA::tick (ed);
        expectTrue (! TA::presetModified (ed),
                    "appearance and analyzer preferences do not modify a sound preset");

        setParam (p, "b1_gain", -3.0f);
        TA::tick (ed);
        juce::MemoryBlock recalled;
        p.getStateInformation (recalled);
        auto restored = std::make_unique<RookEQProcessor>();
        restored->setStateInformation (recalled.getData(), int (recalled.getSize()));
        restored->updatePresetModifiedState();
        expectTrue (restored->presetName() == "Clean Fixture" && restored->presetModified(),
                    "session recall preserves a modified preset label");

        setParam (p, "linearPhase", 1);
        p.markPresetReference ("Phase");
        const auto phaseReference = p.presetReferenceSnapshot().fingerprint;
        setParam (p, "linearPhase", 0);
        setParam (p, "saturationStyle", 3);
        TA::tick (ed);
        expectTrue (TA::presetModified (ed), "Edge alone differs from a linear phase reference");
        p.markPresetReference ("Edge");
        p.getStateInformation (recalled);
        auto legacy = juce::AudioProcessor::getXmlFromBinary (recalled.getData(), int (recalled.getSize()));
        if (legacy != nullptr)
        {
            legacy->removeAttribute ("presetReferenceVersion");
            legacy->setAttribute ("presetReference", juce::String::toHexString (juce::int64 (phaseReference)));
            juce::AudioProcessor::copyXmlToBinary (*legacy, recalled);
            restored->setStateInformation (recalled.getData(), int (recalled.getSize()));
        }
        expectTrue (legacy != nullptr && ! restored->presetModified()
                    && restored->presetReferenceSnapshot().fingerprint == p.presetReferenceSnapshot().fingerprint,
                    "a clean early Preview reference migrates without changing the sound");
        setParam (p, "saturationStyle", 0);
        setParam (p, "saturationDrive", 12);
        TA::tick (ed);
        expectTrue (TA::presetModified (ed), "full Drive alone differs from an Edge reference");
        p.getStateInformation (recalled);
        restored->setStateInformation (recalled.getData(), int (recalled.getSize()));
        expectTrue (restored->presetModified(), "recall preserves different output controls at the same normalized value");
    }

    {
        std::puts ("preset navigation and save target");
        const auto root = juce::File::createTempFile ("-preset-test");
        const auto settings = root.getChildFile ("recent.settings");
        const auto a = root.getChildFile ("a/mix.rookeq");
        const auto b = root.getChildFile ("b/mix.rookeq");
        const auto c = root.getChildFile ("other.rookeq");
        auto processor = std::make_unique<RookEQProcessor>();
        auto& p = *processor;
        prepare (p);
        std::unique_ptr<RookEQEditor> ed (TA::createEditor (p));
        TA::useRecentSettings (*ed, settings);
        int gain = 0;
        for (const auto& file : { c, b, a })
        {
            setParam (p, "b1_gain", float (++gain));
            juce::MemoryBlock state;
            p.getStateInformation (state);
            expectTrue (file.getParentDirectory().createDirectory().wasOk()
                        && file.replaceWithData (state.getData(), state.getSize())
                        && TA::rememberRecentPreset (file, settings), "write isolated preset fixture");
        }
        TA::loadPresetFile (*ed, a);
        TA::browse (*ed, 1);
        const bool next = TA::saveTarget (*ed) == b;
        TA::browse (*ed, 1);
        const bool third = TA::saveTarget (*ed) == c;
        TA::browse (*ed, 1);
        const bool wrapped = TA::saveTarget (*ed) == a;
        TA::browse (*ed, -1);
        expectTrue (next && third && wrapped && TA::saveTarget (*ed) == c
                    && TA::recentPresets (settings).getFile (0) == a,
                    "arrows cycle the entire recent list in either direction without reordering it");
        TA::loadPresetFile (*ed, a);
        TA::loadPresetFile (*ed, b);
        juce::MemoryBlock beforeB, afterB;
        const bool readB = b.loadFileAsData (beforeB);
        expectTrue (p.undo() && TA::saveTarget (*ed) == a && std::abs (getParam (p, "b1_gain") - 3) < 0.001f,
                    "undo restores the exact preset path even with duplicate filenames");
        expectTrue (p.redo() && TA::saveTarget (*ed) == b && p.undo() && TA::save (*ed)
                    && readB && b.loadFileAsData (afterB) && beforeB == afterB,
                    "save after redo and undo leaves the other preset intact");
        p.beginUndoableEdit ("Adjust gain");
        setParam (p, "b1_gain", -9.0f);
        p.endUndoableEdit();
        expectTrue (TA::saveAs (*ed, c) && p.undo() && TA::saveTarget (*ed) == c && p.presetModified()
                    && p.redo() && TA::saveTarget (*ed) == c && ! p.presetModified(),
                    "undoing a knob edit after Save As retains the new file and compares against its saved sound");
        p.beginUndoableEdit ("Adjust gain again");
        setParam (p, "b1_gain", -2.0f);
        p.endUndoableEdit();
        expectTrue (TA::save (*ed) && p.undo() && TA::saveTarget (*ed) == c && p.presetModified()
                    && p.redo() && ! p.presetModified(), "ordinary Save also updates the baseline across undo and redo");
        juce::MemoryBlock session;
        p.getStateInformation (session);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), int (session.getSize()));
        expectTrue (xml != nullptr && ! xml->toString().contains (root.getFileName()),
                    "session data excludes the local preset directory");
        p.setStateInformation (session.getData(), int (session.getSize()));
        expectTrue (TA::saveTarget (*ed) == juce::File(), "host recall cannot inherit a preset overwrite target");
        for (const auto& file : { a, b, c, settings, a.getParentDirectory(), b.getParentDirectory(), root })
            file.deleteFile();
    }

    {
        std::puts ("recent presets");
        const auto settings = juce::File::createTempFile (".settings");
        std::array<juce::File, 6> files;
        for (int i = 0; i < int (files.size()); ++i)
        {
            files[size_t (i)] = juce::File::createTempFile ("-recent-" + juce::String (i) + ".rookeq");
            files[size_t (i)].replaceWithText ("fixture");
            expectTrue (TA::rememberRecentPreset (files[size_t (i)], settings),
                        "a recent preset path persists");
        }

        auto recent = TA::recentPresets (settings);
        expectTrue (recent.getNumFiles() == 5
                        && recent.getFile (0) == files[5]
                        && recent.getFile (4) == files[1],
                    "recent presets are newest-first and capped at five");
        expectTrue (TA::rememberRecentPreset (files[2], settings),
                    "reopening a recent preset persists its promotion");
        recent = TA::recentPresets (settings);
        expectTrue (recent.getNumFiles() == 5 && recent.getFile (0) == files[2],
                    "reopening a preset promotes it without duplication");
        files[4].deleteFile();
        recent = TA::recentPresets (settings);
        expectTrue (recent.getNumFiles() == 4
                        && ! recent.getAllFilenames().contains (files[4].getFullPathName()),
                    "missing recent preset files are removed");
        files[4].replaceWithText ("fixture");
        recent = TA::recentPresets (settings);
        expectTrue (recent.getNumFiles() == 4
                        && ! recent.getAllFilenames().contains (files[4].getFullPathName()),
                    "missing recent preset removal persists if the path returns");

        auto writer = std::make_unique<RookEQProcessor>();
        prepare (*writer);
        writer->themeId = 1;
        writer->editorScalePercent = 75;
        writer->analyzerOn = 1;
        writer->analyzerBlock = 0;
        writer->analyzerSmooth = 1;
        writer->analyzerSpeed = 0;
        writer->analyzerHold = 0;
        writer->analyzerHoldTime = 1;
        writer->analyzerSource = int (RookEQProcessor::AnalyzerSource::post);
        setParam (*writer, "b1_gain", 4.0f);
        juce::MemoryBlock state;
        writer->getStateInformation (state);
        const auto loadable = juce::File::createTempFile ("-loadable.rookeq");
        loadable.replaceWithData (state.getData(), state.getSize());
        writer.reset();

        auto target = std::make_unique<RookEQProcessor>();
        prepare (*target);
        target->themeId = 3;
        target->editorScalePercent = 150;
        target->analyzerOn = 0;
        target->analyzerBlock = 3;
        target->analyzerSmooth = 2;
        target->analyzerSpeed = 2;
        target->analyzerHold = 1;
        target->analyzerHoldTime = 3;
        target->analyzerSource = int (RookEQProcessor::AnalyzerSource::prePost);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (*target));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        const int beforeW = target->editorWidth.load();
        const int beforeH = target->editorHeight.load();
        expectTrue (TA::presetTooltip (ed) == "Preset menu",
                    "the preset selector announces its consolidated menu");
        expectTrue (TA::loadPresetFile (ed, loadable)
                        && std::abs (getParam (*target, "b1_gain") - 4.0f) < 0.001f
                        && TA::presetName (ed) == loadable.getFileNameWithoutExtension()
                        && ! TA::presetModified (ed)
                        && target->themeId.load() == 3
                        && target->editorScalePercent.load() == 150
                        && target->analyzerOn.load() == 0
                        && target->analyzerBlock.load() == 3
                        && target->analyzerSmooth.load() == 2
                        && target->analyzerSpeed.load() == 2
                        && target->analyzerHold.load() == 1
                        && target->analyzerHoldTime.load() == 3
                        && target->analyzerSource.load()
                            == int (RookEQProcessor::AnalyzerSource::prePost)
                        && TA::analyzerPreferencesMatch (
                            ed, 0, int (RookEQProcessor::AnalyzerSource::prePost),
                            3, 2, 2, 1, 3)
                        && TA::textColour (ed) == rookeq::themeById (3).text
                        && target->editorWidth.load() == beforeW
                        && target->editorHeight.load() == beforeH,
                    "a sound preset loads without replacing editor preferences");

        settings.deleteFile();
        loadable.deleteFile();
        for (auto& file : files)
            file.deleteFile();
    }

    {
        std::puts ("graph mode leaves band placement alone");
        RookEQProcessor p;
        prepare (p);
        for (int band = 0; band < 3; ++band)
        {
            const auto pre = "b" + juce::String (band + 1) + "_";
            setParam (p, pre + "on", 1.0f);
            setParam (p, pre + "shape", float (int (rookeq::Shape::bell)));
            setParam (p, pre + "freq", 250.0f * float (1 << (2 * band)));
            setParam (p, pre + "gain", 3.0f + float (band));
            setParam (p, pre + "place", float (band));
        }
        p.markPresetReference ("Mode Fixture");
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        TA::tick (ed);
        std::vector<float> soundBefore;
        for (auto* parameter : p.getParameters()) soundBefore.push_back (parameter->getValue());
        auto soundUnchanged = [&]
        {
            for (int i = 0; i < p.getParameters().size(); ++i)
                if (p.getParameters()[i]->getValue() != soundBefore[size_t (i)]) return false;
            return true;
        };
        for (int band = 0; band < 3; ++band)
            for (int mode = 0; mode < 3; ++mode)
            {
                TA::clickBandOverview (ed, band);
                TA::tick (ed);
                TA::panelMode (ed).setSelectedItemIndex (mode, juce::sendNotificationSync);
                TA::tick (ed);
                expectTrue (p.editorView.load() == mode
                                && TA::panelMode (ed).getSelectedItemIndex() == mode
                                && TA::live (ed, mode)
                                && soundUnchanged() && ! TA::presetModified (ed)
                                && ! TA::undoEnabled (ed),
                            "changing graph mode with a selected band preserves every sound parameter");
                if (argc == 3 && std::strcmp (argv[1], "--mode-snapshots") == 0 && band == 0)
                {
                    for (int tick = 0; tick < 30; ++tick) TA::tick (ed);
                    juce::FileOutputStream stream (juce::File (argv[2]).getChildFile (
                        "view-" + juce::String (mode) + ".png"));
                    stream.setPosition (0); stream.truncate();
                    const auto snapshot = ed.createComponentSnapshot (
                        ed.getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
                    if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (snapshot, stream))
                        return 3;
                }
            }

        TA::select (ed, -1);
        expectTrue (TA::panelMode (ed).isEnabled(), "graph mode stays available without a selected band");
        expectTrue (! TA::panelDelete (ed).getToggleState() && ! TA::anyShapeSelected (ed)
                    && soundUnchanged(), "deselect clears band power and shape highlights without changing sound");
        TA::panelMode (ed).setSelectedItemIndex (1, juce::sendNotificationSync);
        setParam (p, "b1_place", 2.0f);
        TA::tick (ed);
        expectTrue (p.editorView.load() == 1 && TA::panelMode (ed).getSelectedItemIndex() == 1,
                    "automating a band placement does not move the graph view");

        juce::MemoryBlock saved;
        p.getStateInformation (saved);
        TA::panelMode (ed).setSelectedItemIndex (0, juce::sendNotificationSync);
        p.setStateInformation (saved.getData(), int (saved.getSize()));
        TA::tick (ed);
        expectTrue (p.editorView.load() == 1 && TA::panelMode (ed).getSelectedItemIndex() == 1
                        && getParam (p, "b1_place") == 2.0f,
                    "session recall restores the view independently of band placement");

        auto mono = p.getBusesLayout();
        mono.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
        mono.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
        p.setBusesLayout (mono);
        TA::tick (ed);
        expectTrue (p.editorView.load() == 0 && TA::panelMode (ed).getSelectedItemIndex() == 0
                        && ! TA::panelMode (ed).isItemEnabled (2)
                        && ! TA::panelMode (ed).isItemEnabled (3)
                        && getParam (p, "b1_place") == 2.0f,
                    "mono fallback changes only the view and disables Mid and Side choices");
    }

    for (int mode = 0; mode < 3; ++mode)
    {
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        TA::tick (ed);
        TA::panelMode (ed).setSelectedItemIndex (mode, juce::sendNotificationSync);
        const auto click = eventAt (ed, TA::plot (ed).getCentre().toFloat(), 1);
        TA::down (ed, click);
        TA::up (ed, click);
        TA::tick (ed);
        expectTrue (getParam (p, "b1_on") == 1.0f && getParam (p, "b1_place") == float (mode),
                    "a graph click creates a new band in the chosen view's mode");
    }

    {
        std::puts ("compact band overview");
        RookEQProcessor p;
        prepare (p);
        setParam (p, "b1_on", 1.0f);
        setParam (p, "b1_place", float (int (rookeq::Placement::stereo)));
        setParam (p, "b2_on", 1.0f);
        setParam (p, "b2_shape", float (int (rookeq::Shape::bell)));
        setParam (p, "b2_gain", 4.0f);
        setParam (p, "b2_place", float (int (rookeq::Placement::mid)));
        setParam (p, "b2_dynon", 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1040, 560);
        TA::tick (ed);

        expectTrue (! TA::bandOverviewBounds (ed).isEmpty()
                        && ! TA::bandOverviewBounds (ed).intersects (TA::bandPanelBounds (ed)),
                    "the compact band overview fits beside the panel at minimum size");
        expectTrue (TA::bandOverviewState (
                        ed, 0, true, true, rookeq::Placement::stereo, false, false)
                        && TA::bandOverviewState (
                            ed, 1, true, true, rookeq::Placement::mid, true, false)
                        && TA::bandOverviewState (
                            ed, 2, false, false, rookeq::Placement::stereo, false, false),
                    "overview cells report occupancy, enabled state, placement and dynamics");

        for (int theme = 0; theme < rookeq::kNumThemes; ++theme)
        {
            TA::selectTheme (ed, theme);
            TA::tick (ed);
            const float empty = TA::bandNumberBrightness (ed, 2);
            setParam (p, "b3_gain", 4.0f);
            TA::tick (ed);
            const float saved = TA::bandNumberBrightness (ed, 2);
            setParam (p, "b3_on", 1.0f);
            TA::tick (ed);
            const float active = TA::bandNumberBrightness (ed, 2);
            expectTrue (empty > 0.20f && saved > empty + 0.08f && active > saved + 0.08f && active > 0.60f,
                        "empty band numbers are dimmer than saved off bands and active bands stay bright");
            setParam (p, "b3_on", 0.0f);
            setParam (p, "b3_gain", 0.0f);
            TA::tick (ed);
            expectTrue (TA::bandNumberBrightness (ed, 2) == empty, "clearing a band restores its dim number");
        }

        TA::clickBandOverview (ed, 1);
        TA::tick (ed);
        expectTrue (TA::selectedBand (ed) == 1 && TA::panelBand (ed) == 1
                        && p.editorView.load() == int (rookeq::Placement::mid)
                        && std::abs (getParam (p, "b2_gain") - 4.0f) < 0.001f
                        && TA::bandOverviewState (
                            ed, 1, true, true, rookeq::Placement::mid, true, true),
                    "an overview click selects the band and its placement without changing sound");

        setParam (p, "b2_on", 0.0f);
        TA::tick (ed);
        expectTrue (TA::bandOverviewState (
                        ed, 1, true, false, rookeq::Placement::mid, true, true),
                    "an off band with saved settings remains selectable in the overview");
        TA::clickBandOverview (ed, 2);
        expectTrue (TA::selectedBand (ed) == 1 && p.editorView.load() == int (rookeq::Placement::mid),
                    "an unused overview cell is inert");
    }

    {
        std::puts ("overlapping node selection");
        auto processor = std::make_unique<RookEQProcessor>();
        prepare (*processor);
        twoBands (*processor);
        setParam (*processor, "b2_shape", float (int (rookeq::Shape::bell)));
        setParam (*processor, "b2_freq", 1000.0f);
        setParam (*processor, "b2_gain", 6.0f);
        setParam (*processor, "b3_on", 1.0f);
        setParam (*processor, "b3_shape", float (int (rookeq::Shape::bell)));
        setParam (*processor, "b3_freq", 1000.0f);
        setParam (*processor, "b3_gain", 6.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (*processor));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1180, 620);
        pump (120);

        const auto position = TA::node (ed, 0);
        auto click = [&]
        {
            const auto event = eventAt (ed, position, 1);
            TA::down (ed, event);
            TA::up (ed, event);
            TA::tick (ed);
            return TA::selectedBand (ed);
        };

        expectTrue (click() == 0 && click() == 1 && click() == 2,
                    "repeated clicks cycle overlapping nodes in ascending band order");
        expectTrue (click() == 0,
                    "overlap cycling wraps from the highest candidate to the lowest");
        expectTrue (std::abs (getParam (*processor, "b1_gain") - 6.0f) < 0.001f
                        && std::abs (getParam (*processor, "b2_gain") - 6.0f) < 0.001f
                        && std::abs (getParam (*processor, "b3_gain") - 6.0f) < 0.001f,
                    "cycling selection does not change any overlapping band's sound");
    }

    {
        std::puts ("plugin-local undo and redo controls");
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1040, 560);
        TA::tick (ed);

        expectTrue (! TA::undoEnabled (ed) && ! TA::redoEnabled (ed),
                    "Undo and Redo start disabled");
        expectTrue (! TA::undoBounds (ed).isEmpty() && ! TA::redoBounds (ed).isEmpty()
                        && TA::undoBounds (ed).getWidth() == 30 && TA::redoBounds (ed).getWidth() == 30
                        && TA::undoRedoUseGlyphs (ed)
                        && TA::undoBounds (ed).getRight() == TA::redoBounds (ed).getX()
                        && TA::nextPresetBounds (ed).getRight() < TA::undoBounds (ed).getX(),
                    "Undo and Redo use adjacent glyph controls after the preset console");

        p.beginUndoableEdit ("Editor fixture");
        setParam (p, "b1_gain", 5.0f);
        p.endUndoableEdit();
        TA::tick (ed);
        expectTrue (TA::undoEnabled (ed) && ! TA::redoEnabled (ed),
                    "the editor enables Undo after a local edit");
        const float undoContrast = TA::undoContrast (ed);
        const float redoContrast = TA::redoContrast (ed);
        std::printf ("  enabled Undo contrast %.3f, disabled Redo contrast %.3f\n",
                     undoContrast, redoContrast);
        expectTrue (undoContrast > redoContrast * 1.5f,
                    "an available Undo is visibly stronger than disabled Redo");
        TA::clickUndo (ed);
        TA::tick (ed);
        expectTrue (std::abs (getParam (p, "b1_gain")) < 0.01f
                        && ! TA::undoEnabled (ed) && TA::redoEnabled (ed),
                    "the Undo button restores state and enables Redo");
        TA::clickRedo (ed);
        expectTrue (std::abs (getParam (p, "b1_gain") - 5.0f) < 0.01f,
                    "the Redo button restores the edit");

        const juce::ModifierKeys command (juce::ModifierKeys::commandModifier);
        expectTrue (ed.keyPressed (juce::KeyPress ('z', command, 0))
                        && std::abs (getParam (p, "b1_gain")) < 0.01f,
                    "Command/Ctrl+Z invokes plugin-local Undo");
        expectTrue (ed.keyPressed (juce::KeyPress ('y', command, 0))
                        && std::abs (getParam (p, "b1_gain") - 5.0f) < 0.01f,
                    "Command/Ctrl+Y invokes plugin-local Redo");
        ed.keyPressed (juce::KeyPress ('z', command, 0));
        const juce::ModifierKeys commandShift (
            juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier);
        expectTrue (ed.keyPressed (juce::KeyPress ('z', commandShift, 0))
                        && std::abs (getParam (p, "b1_gain") - 5.0f) < 0.01f,
                    "Command/Ctrl+Shift+Z invokes plugin-local Redo");
    }

    {
        std::puts ("Linear phase output control");
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<RookEQEditor> ed (TA::createEditor (p));
        ed->setVisible (true);
        ed->setSize (1040, 560);
        auto& button = TA::phaseButton (*ed);
        const auto phase = ed->getLocalArea (&button, button.getLocalBounds());
        expectTrue (button.isVisible() && button.isEnabled() && button.getWantsKeyboardFocus()
                        && TA::bandPanelBounds (*ed).contains (phase)
                        && phase.getX() > ed->getWidth() / 2
                        && ed->getComponentAt (phase.getCentre()) == &button,
                    "Lin Phase is reachable in the lower right without selecting a band");
        expectTrue (! button.getToggleState() && getParam (p, "linearPhase") == 0.0f,
                    "regular EQ is selected by default");
        const auto click = eventAt (button, button.getLocalBounds().getCentre().toFloat(), 1);
        juce::Component& target = button;
        target.mouseDown (click);
        target.mouseUp (click);
        expectTrue (button.getToggleState() && getParam (p, "linearPhase") == 1.0f,
                    "clicking Lin Phase enables the processor parameter");
        expectTrue (p.undo() && ! p.canUndo() && ! button.getToggleState()
                        && getParam (p, "linearPhase") == 0.0f,
                    "one undo restores regular EQ and the button");
        setParam (p, "linearPhase", 1.0f);
        expectTrue (button.getToggleState() && ! p.canUndo(),
                    "a host change updates Lin Phase without another edit");
    }

    {
        RookEQProcessor p;
        prepare (p);
        std::unique_ptr<RookEQEditor> ed (TA::createEditor (p));
        ed->setVisible (true);
        ed->setSize (1040, 560);
        auto& style = TA::saturation (*ed);
        auto& drive = TA::drive (*ed);
        expectTrue (style.getText() == "Off" && style.getNumItems() == 4 && drive.getValue() == 0
                    && style.getTitle().isNotEmpty() && drive.getTitle().isNotEmpty()
                    && style.isEnabled() && drive.isEnabled()
                    && style.getParentComponent() == TA::phaseButton (*ed).getParentComponent()
                    && drive.getParentComponent() == style.getParentComponent()
                    && style.getX() == TA::phaseButton (*ed).getX() && drive.getX() > style.getRight()
                    && style.getBounds().getCentreY() == drive.getBounds().getCentreY()
                    && drive.getRight() == TA::settingsBounds (*ed).getRight()
                    && drive.getBottom() < TA::phaseButton (*ed).getY(),
                    "style and Drive form one row above Lin Phase and Settings at minimum width");
        style.setSelectedItemIndex (1, juce::sendNotificationSync);
        expectTrue (getParam (p, "saturationStyle") == 1 && style.getText() == "Round"
                    && p.undo() && style.getText() == "Off", "choosing a style is one undoable edit");
        setParam (p, "saturationStyle", 2);
        setParam (p, "saturationDrive", 12);
        expectTrue (style.getText() == "Warm" && drive.getValue() == 12 && drive.getTextFromValue (12) == "12.0 dB",
                    "host saturation and drive changes reach the editor");
        style.setSelectedItemIndex (3, juce::sendNotificationSync);
        drive.setValue (5.5, juce::sendNotificationSync);
        expectTrue (style.getText() == "Edge" && getParam (p, "saturationStyle") == 3
                    && getParam (p, "saturationDrive") == 5.5f, "drive and style changes reach the processor");
        drive.mouseDown (eventAt (drive, { 18.0f, 18.0f }, 1));
        drive.setValue (8.0, juce::sendNotificationSync);
        ed.reset();
        expectTrue (p.undo() && getParam (p, "saturationDrive") == 5.5f,
                    "closing during a Drive drag releases the gesture and leaves undo usable");
    }

    {
        std::puts ("A/B comparison controls");
        RookEQProcessor p;
        prepare (p);
        p.themeId.store (0);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        ed.setSize (1040, 560);
        TA::tick (ed);

        expectTrue (TA::comparisonASelected (ed) && ! TA::comparisonBSelected (ed),
                    "comparison A starts selected");
        expectTrue (TA::comparisonABounds (ed).getWidth() == 30
                        && TA::copyComparisonBounds (ed).getWidth() == 30
                        && TA::comparisonBBounds (ed).getWidth() == 30
                        && TA::comparisonABounds (ed).getRight() == TA::copyComparisonBounds (ed).getX()
                        && TA::copyComparisonBounds (ed).getRight() == TA::comparisonBBounds (ed).getX()
                        && ! TA::comparisonBBounds (ed).intersects (TA::undoBounds (ed))
                        && TA::previousPresetBounds (ed).getRight() == TA::presetBounds (ed).getX()
                        && TA::presetBounds (ed).getRight() == TA::nextPresetBounds (ed).getX()
                        && TA::presetArrowsUseGlyphs (ed)
                        && TA::themeBounds (ed).isEmpty()
                        && float (TA::previousPresetBounds (ed).getX()) > TA::brandBadgeBounds (ed).getRight()
                        && TA::comparisonBBounds (ed).getRight() < TA::taglineBounds (ed).getX()
                        && TA::previousPresetBounds (ed).getX() + TA::comparisonBBounds (ed).getRight() == ed.getWidth(),
                    "presets, history and A/B form one centred header group");
        expectTrue (TA::copyComparisonIcon (ed) == rookeq::Icon::arrowRight
                        && TA::copyComparisonTooltip (ed) == "Copy A to B",
                    "the middle control uses a right arrow and names the copy direction");

        setParam (p, "b1_gain", 5.0f);
        auto saveCopyFrame = [&] (const char* name)
        {
            if (argc != 3 || std::strcmp (argv[1], "--copy-snapshots") != 0) return;
            juce::FileOutputStream stream (juce::File (argv[2]).getChildFile (name));
            stream.setPosition (0); stream.truncate();
            if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (TA::comparisonImage (ed), stream))
                ++failures;
        };
        const auto copyIdle = TA::copyAccentLevel (ed);
        const auto destinationIdle = TA::copyAccentLevel (ed, true);
        saveCopyFrame ("copy-idle.png");
        TA::clickCopyComparison (ed);
        const auto copyLit = TA::copyAccentLevel (ed);
        const auto destinationLit = TA::copyAccentLevel (ed, true);
        saveCopyFrame ("copy-lit.png");
        expectTrue (copyLit > copyIdle + 5.0f && destinationLit > destinationIdle + 5.0f,
                    "Copy A to B and its destination immediately render an accent confirmation");
        for (int tick = 0; tick < 15; ++tick) TA::tick (ed);
        const auto copyHalf = TA::copyAccentLevel (ed);
        const auto destinationHalf = TA::copyAccentLevel (ed, true);
        saveCopyFrame ("copy-half.png");
        TA::clickCopyComparison (ed);
        expectTrue (copyHalf > copyIdle && copyHalf < copyLit
                        && destinationHalf > destinationIdle && destinationHalf < destinationLit
                        && std::abs (TA::copyAccentLevel (ed) - copyLit) < 0.01f
                        && std::abs (TA::copyAccentLevel (ed, true) - destinationLit) < 0.01f,
                    "both confirmations fade together and another click restarts both immediately");
        for (int tick = 0; tick < 30; ++tick) TA::tick (ed);
        saveCopyFrame ("copy-done.png");
        expectTrue (std::abs (TA::copyAccentLevel (ed) - copyIdle) < 0.01f
                        && std::abs (TA::copyAccentLevel (ed, true) - destinationIdle) < 0.01f
                        && TA::comparisonASelected (ed) && ! TA::comparisonBSelected (ed),
                    "both confirmations return to idle in half a second without switching slots");
        TA::clickComparisonB (ed);
        TA::tick (ed);
        expectTrue (TA::comparisonBSelected (ed)
                        && std::abs (getParam (p, "b1_gain") - 5.0f) < 0.01f,
                    "the middle control copies A to B before B is recalled");
        setParam (p, "b1_gain", -3.0f);
        TA::clickComparisonA (ed);
        TA::tick (ed);
        expectTrue (TA::comparisonASelected (ed)
                        && std::abs (getParam (p, "b1_gain") - 5.0f) < 0.01f,
                    "the A control recalls A after B was edited");
    }

    {
        std::puts ("low-rate frequency notice and parameter preservation");
        RookEQProcessor p;
        prepare (p);
        setParam (p, "b1_on", 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> base (TA::createEditor (p));
        auto& ed = *dynamic_cast<RookEQEditor*> (base.get());
        ed.setVisible (true);
        pump (200);
        for (double sr : { 16000.0, 22050.0, 32000.0, 40000.0, 44100.0, 48000.0 })
        {
            p.releaseResources();
            p.setRateAndBufferSizeDetails (sr, 256);
            p.prepareToPlay (sr, 256);
            for (int width : { 1040, 2400 })
            {
                ed.setSize (width, width == 1040 ? 560 : 1300);
                for (float frequency : { 1000.0f, 20000.0f })
                {
                    setParam (p, "b1_freq", frequency);
                    const float stored = getParam (p, "b1_freq");
                    TA::select (ed, 0);
                    auto img = TA::curve (ed);
                    int noticePixels = 0;
                    for (int y = 4; y < 20; ++y)
                        for (int x = 8; x < 588; ++x)
                            if (img.getPixelAt (x, y).getBrightness() > 0.1f) ++noticePixels;
                    const bool limited = frequency == 20000.0f && sr <= 40000.0;
                    expectTrue (limited ? noticePixels > 100 : noticePixels == 0,
                                "the actual curve paint shows a notice only for a clamped selected frequency");
                    expectTrue (getParam (p, "b1_freq") == stored && std::abs (TA::panelFreq (ed).getValue() - stored) < 0.01,
                                "a sample-rate change and paint preserve requested frequency and its control");
                    if (limited)
                    {
                        const char* cap = sr == 16000.0 ? "7840.0" : sr == 22050.0 ? "10805"
                                        : sr == 32000.0 ? "15680" : "19600";
                        juce::Image expected (juce::Image::RGB, img.getWidth(), img.getHeight(), true);
                        {
                            juce::Graphics g (expected);
                            g.setColour (TA::textColour (ed));
                            g.setFont (rookeq::bodyFont (12.0f));
                            g.drawText (juce::String ("Band 1: 20000 Hz requested, limited to ") + cap + " Hz",
                                        8, 4, 580, 16, juce::Justification::centredLeft, false);
                        }
                        bool exact = true;
                        for (int y = 0; y < 16; ++y)
                            for (int x = 0; x < 588; ++x)
                                exact = exact && img.getPixelAt (x, y + 4) == expected.getPixelAt (x, y + 4);
                        expectTrue (exact, "the painted limit number matches the independently specified sample-rate fixture");
                    }
                    const auto a = TA::plot (ed);
                    if (sr < 40000.0)
                    {
                        const char* ceiling = sr == 16000.0 ? "8000.0" : sr == 22050.0 ? "11025" : "16000";
                        juce::Image expected (juce::Image::RGB, 148, 16, true);
                        {
                            juce::Graphics g (expected);
                            g.setColour (rookeq::themeById (p.themeId.load()).textDim);
                            g.setFont (rookeq::bodyFont (11.0f));
                            g.drawText (juce::String ("Nyquist ") + ceiling + " Hz", 0, 0, 148, 16,
                                        juce::Justification::centredRight, false);
                        }
                        const int labelX = int (rookeq::curve::fToX (0.5 * sr, a.getX(), a.getWidth(),
                                                                    rookeq::curve::kGaugeAxisWarp)) - a.getX() - 154;
                        bool exact = true;
                        for (int y = 0; y < 16; ++y)
                            for (int x = 0; x < 148; ++x)
                                exact = exact && img.getPixelAt (x + labelX, y + 24) == expected.getPixelAt (x, y);
                        expectTrue (exact, "the painted Nyquist label follows the current host rate");
                    }
                    const double expectedX = rookeq::curve::fToX (stored, a.getX(), a.getWidth(), rookeq::curve::kGaugeAxisWarp);
                    expectTrue (std::abs (TA::node (ed, 0).x - expectedX) < 0.01,
                                "the frequency handle remains at its requested coordinate");
                    TA::select (ed, -1);
                    img = TA::curve (ed);
                    bool clear = true;
                    for (int y = 4; y < 20; ++y)
                        for (int x = 8; x < 588; ++x)
                            clear = clear && img.getPixelAt (x, y).getBrightness() <= 0.1f;
                    expectTrue (clear, "deselecting the band removes its limit notice");
                }
            }
        }
    }

    accessibilityChecks();
    diagnosticEditorChecks();
    std::printf ("\n%d checks, %d failures\n", checks, failures);
    std::printf ("%s\n", failures == 0 ? "ALL EDITOR CHECKS PASSED" : "EDITOR CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}
