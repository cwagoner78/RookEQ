#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "plugin/CurveMap.h"
#include "plugin/IconGlyphs.h"
#include "plugin/MomentaryButton.h"
#include "plugin/RookEQLookAndFeel.h"
#include "plugin/ShapeGlyphs.h"
#include "plugin/Theme.h"
#include "plugin/PluginProcessor.h"
#include "plugin/Spectrum.h"

class RookEQEditor : public juce::AudioProcessorEditor,
                     private juce::Timer
{
    friend struct RookEQEditorTestAccess;

public:
    explicit RookEQEditor (RookEQProcessor&);
    ~RookEQEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    RookEQEditor (RookEQProcessor&, const juce::File& themePreferenceFile);
    void timerCallback() override;
    void parentHierarchyChanged() override;
    void drawCurve (juce::Graphics&, juce::Rectangle<int> area);
    void drawGrid (juce::Graphics&, juce::Rectangle<int> area);

    // Slider callbacks can run during teardown. Keep gesture state alive until they detach.
    struct FieldGesture
    {
        juce::Slider* slider = nullptr;
        int band = -1;
        juce::String param;

        bool holds (int index, const char* suffix) const
        {
            return slider != nullptr && band == index && param == suffix;
        }
    };
    FieldGesture tagDrag, panelDrag;
    static void trackFieldGesture (FieldGesture&, juce::Slider&, const int& shownBand, const char* param);
    void endFieldGesture (FieldGesture&);
    std::array<juce::String, 3> globalDragParam;
    void endGlobalFieldGestures();
    int auditionOnBand = -1;

    using SliderAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttach  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    bool rebuildDisplayDesigns();
    double displayMagnitudeDb (double f, int placementGroup) const;
    double liveDisplayMagnitudeDb (double f, int placementGroup) const;
    double bandMagnitudeDb (double f, int band) const;
    void updateDisplayRange();

    static constexpr int kMeterHoldTicks = 72;
    struct MeterState
    {
        float db[2]     { -120.0f, -120.0f };
        float holdDb[2] { -120.0f, -120.0f };
        int   holdTicks[2] { 0, 0 };
        bool  clipped[2] { false, false };
        std::array<float, kMeterHoldTicks> recentPeaks {};
        size_t nextPeak = 0;
        float peak = 0;
        juce::String peakText() const;
    };
    bool updateMeter (MeterState&, rookeq::LevelProbe&);
    void drawMeter (juce::Graphics&, juce::Rectangle<int>, const MeterState&) const;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    rookeq::Band bandFromParams (int band) const;

    struct HandleInfo
    {
        juce::Point<float> pos;
        bool live = false;
        bool inView = true;
        bool modeHidden = false;
        bool bandOn = false;
        double alpha = 0.0;
        // Keep model coordinates during fade-out so the node follows resizes.
        double modelFreq = 1000.0;
        double modelNodeDb = 0.0;
        rookeq::Placement placement = rookeq::Placement::stereo;
    };
    std::array<HandleInfo, RookEQProcessor::numBands> handles {};
    void updateHandlePositions();
    void advanceHandleFades();
    int bandAtPosition (juce::Point<float>, double radius = rookeq::curve::kHandleHitRadiusPx) const;
    int bandForClickAtPosition (juce::Point<float>) const;
    double nearestHandleDistance (juce::Point<float>) const;
    void drawHandles (juce::Graphics&, juce::Rectangle<int> area) const;

    struct Ghost
    {
        int  slot = -1;
        rookeq::Band band {};
        rookeq::BandDesign design {};
        juce::Point<float> pos;
        double alpha = 0.0;
    };
    Ghost ghost;
    void updateGhost();
    void drawGhost (juce::Graphics&, juce::Rectangle<int> area) const;
    void drawListenRange (juce::Graphics&, juce::Rectangle<int> area) const;
    double listenAlpha = 0.0;
    int listenShownBand = -1;
    juce::Rectangle<float> drawShapeGlyph (juce::Graphics&, juce::Rectangle<int> area,
                                           rookeq::Shape, juce::Point<float> node,
                                           juce::Colour, float fade) const;
    void drawFreqGainReadout (juce::Graphics&, juce::Rectangle<int> area,
                              float midX, float topY, float bottomY,
                              double frequencyHz, bool hasGain, double gainDb,
                              juce::Colour, float fade, bool stackAboveAnchor = false) const;
    juce::Rectangle<float> cutFrequencyReadoutBounds (int band, juce::Rectangle<int> area) const;
    rookeq::Band bandForClickAt (juce::Point<float> p, int slot) const;
    int freeBandSlot() const;
    bool bandIsOn (int band) const;
    double ghostMagnitudeDb (double f) const;
    juce::Point<float> lastMousePos;
    bool mouseOverCurve = false;

    juce::RangedAudioParameter* bandParam (int band, const char* suffix) const;
    void setBandParam (int band, const char* suffix, double value);
    void setBandParamAsGesture (int band, const char* suffix, double value);

    void beginCurveDrag (int band, juce::Point<float> grabPoint);
    void endCurveDrag();

    void writeBand (int band, const rookeq::Band&);
    void deleteBand (int band);
    void resetBand (int band);
    bool bandHasSavedSettings (const rookeq::Band&, int band) const;

    enum class VertMode
    {
        none,
        gain,
        cutQ,       // HP/LP: the corner, 20*log10(Q) - 3.01 dB, at every slope
    };

    struct CurveDrag
    {
        int band = -1;
        VertMode vert = VertMode::none;
        rookeq::Shape shape {};
        VertMode gestureMode = VertMode::none;
        double grabFreq = 0.0;
        double grabX = 0.0;
        double nodeDb = 0.0;
        double lastY = 0.0;
    };
    static VertMode vertModeFor (const rookeq::Band&) noexcept;
    static const char* vertParamName (VertMode) noexcept;
    void setVertGesture (VertMode);
    CurveDrag drag;
    int hoverBand = -1;
    int chromeBand = -1;
    int chromeWantBand() const;

    struct GlyphButton : juce::Button
    {
        GlyphButton() : juce::Button ({}) {}
        rookeq::Shape shape = rookeq::Shape::bell;
        juce::String shortLabel;
        void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    struct IconGlyphButton : juce::Button
    {
        IconGlyphButton() : juce::Button ({}) {}
        rookeq::Icon icon = rookeq::Icon::power;
        void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    struct TagGlyphButton : juce::Button
    {
        TagGlyphButton() : juce::Button ({}) {}
        bool dynamicsGlyph = false;
        void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    struct IconButton : juce::Button
    {
        enum class ConsoleEdge { none, left, middle, right };
        IconButton() : juce::Button ({}) {}
        rookeq::Icon icon = rookeq::Icon::power;
        juce::String text;
        float labelHeight = 10.5f;
        ConsoleEdge consoleEdge = ConsoleEdge::none;
        float feedbackAlpha = 0.0f;
        void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    struct PresetButton : juce::Button
    {
        PresetButton() : juce::Button ({}) {}
        juce::String name;
        bool modified = false;
        bool consoleCentre = false;
        void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    };

    struct ShapePicker : juce::Component
    {
        std::array<GlyphButton, 8> buttons;
        int currentIndex = -1;
        juce::Colour highlightColour { juce::Colours::white };
        juce::Colour cardColour { juce::Colours::black };
        std::function<void (int)> onPick;

        ShapePicker();
        void paint (juce::Graphics&) override;
        void resized() override;
    };
    ShapePicker shapePicker;
    void openShapePicker (juce::Rectangle<int> triggerScreenBounds, int currentShapeIdx,
                         juce::Colour bandColour, std::function<void (int)> onPick);
    void closeShapePicker();
    void syncShapePickerHighlight (int currentShapeIdx, juce::Colour bandColour);
    bool shapePickerOpen = false;

    struct SlopePicker : juce::Component
    {
        std::array<juce::TextButton, 16> buttons;
        int currentValue = -1;
        juce::Colour highlightColour { juce::Colours::white };
        juce::Colour cardColour { juce::Colours::black };
        std::function<void (int)> onPick;

        SlopePicker();
        void paint (juce::Graphics&) override;
        void resized() override;
    };
    SlopePicker slopePicker;
    void openSlopePicker (juce::Rectangle<int> triggerScreenBounds, int currentValueDbPerOct,
                         juce::Colour bandColour, std::function<void (int)> onPick);
    void closeSlopePicker();
    void syncSlopePickerHighlight (int currentValueDbPerOct, juce::Colour bandColour);
    bool slopePickerOpen = false;

    struct BandTag : juce::Component
    {
        RookEQEditor* owner = nullptr;
        int shownBand = -1;
        juce::Colour bandColour;
        std::function<void()> onBodyClick;

        TagGlyphButton dynExpandBtn;
        rookeq::MomentaryButton<TagGlyphButton> listenBtn;
        IconGlyphButton dynOnBtn;
        rookeq::MomentaryButton<juce::TextButton> dynAuditionBtn { "IN" };
        juce::TextButton dynExternal { "SC" };
        juce::Slider dynThreshold, dynAttack, dynRelease;
        juce::Label dynAttackLab, dynReleaseLab;
        juce::Label dynMaxValue, dynNowValue, dynThresholdValue;
        std::unique_ptr<ButtonAttach> dynOnAtt, dynExternalAtt;
        std::unique_ptr<SliderAttach> dynThresholdAtt, dynAttackAtt, dynReleaseAtt;

        struct DynMeter : juce::Component, juce::SettableTooltipClient
        {
            static constexpr float kFloorDb = -48.0f, kCeilDb = -6.0f;
            static constexpr float kBarW = 12.0f, kBallDiameter = 11.0f;
            double envelopeDb = -180.0;
            juce::Colour bandColour { juce::Colours::white };
            juce::Slider* thresholdSlider = nullptr;
            std::function<void()> onDragStart, onDragEnd;

            void paint (juce::Graphics&) override;
            void mouseDown (const juce::MouseEvent&) override;
            void mouseDrag (const juce::MouseEvent&) override;
            void mouseUp (const juce::MouseEvent&) override;
            bool keyPressed (const juce::KeyPress&) override;
            std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

        private:
            void setThreshold (double);
            void dragTo (const juce::MouseEvent&);
            float yFor (float db) const noexcept;
        };
        DynMeter dynMeter;
        bool dynExpanded = false;
        bool sidechainAvailable = false;

        static constexpr int kW = 144;
        static constexpr int kWExpanded = 256;
        int wantedWidth() const  { return dynExpanded ? kWExpanded : kW; }
        int wantedHeight() const;

        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
    };
    BandTag tag;
    int selectedBand = -1;
    int bandCreatedThisClick = -1;
    bool creationUndoOpen = false;
    bool dynamicsTabOnScreen() const;
    // Allow time for the pointer to cross the gap between the node and its tag.
    int tagLingerTicks = 0;
    juce::Point<float> tagAnchor;
    int tagPlacedBand = -1;
    double tagAlpha = 0.0;
    bool tagWanted = false;
    void refreshTag();
    struct AuditionHoldListener : juce::MouseListener
    {
        RookEQEditor& owner;
        explicit AuditionHoldListener (RookEQEditor& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override { owner.auditionPressed (e); }
        void mouseUp   (const juce::MouseEvent&)   override { owner.auditionReleased(); }
    };
    AuditionHoldListener auditionHoldListener { *this };
    struct ListenHoldListener : juce::MouseListener
    {
        RookEQEditor& owner;
        explicit ListenHoldListener (RookEQEditor& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override { owner.listenPressed (e); }
        void mouseDrag (const juce::MouseEvent& e) override { owner.listenDragged (e); }
        void mouseUp   (const juce::MouseEvent&)   override { owner.listenReleased(); }
    };
    ListenHoldListener listenHoldListener { *this };
    void listenPressed (const juce::MouseEvent&);
    void startBandListen (float screenX);
    void listenDragged (const juce::MouseEvent&);
    void listenReleased();
    int listenHeldBand = -1;
    int listenPlacementBand = -1;
    float listenStartScreenX = 0.0f;
    double listenStartX = 0.0;
    int listenTagStartX = 0;
    int listenTagLockedY = 0;
    void auditionPressed (const juce::MouseEvent&);
    void auditionReleased();
    bool tagFieldBusy() const;
    bool tagInUse() const;

    struct BandOverview : juce::Component
    {
        struct BandButton : juce::Button
        {
            BandButton() : juce::Button ({}) {}
            BandOverview* overview = nullptr;
            int band = -1;
            rookeq::Placement placement = rookeq::Placement::stereo;
            bool occupied = false;
            bool bandEnabled = false;
            bool dynamicsOn = false;
            bool selected = false;

            void paintButton (juce::Graphics&, bool isMouseOverButton,
                              bool isButtonDown) override;
        };

        RookEQEditor* owner = nullptr;
        std::array<BandButton, RookEQProcessor::numBands> buttons;
        static constexpr int kW = 210;
        static constexpr int kH = 137;

        BandOverview();
        void paint (juce::Graphics&) override;
        void resized() override;
    };
    BandOverview bandOverview;
    void refreshBandOverview();
    void selectBandFromOverview (int band);

    struct BandPanel : juce::Component
    {
        RookEQEditor* owner = nullptr;
        juce::ComboBox shape;
        GlyphButton shapeBtn;
        std::array<GlyphButton, 8> filterButtons;
        juce::Slider freq, gain, q;
        juce::TextButton slopeBtn;
        juce::ComboBox modeBox, slopeBox;
        juce::Label filterLab, freqLab, gainLab, qLab, modeLab, slopeLab;
        IconGlyphButton deleteBtn;
        std::unique_ptr<SliderAttach> freqAtt, gainAtt, qAtt;
        std::unique_ptr<ComboAttach> shapeAtt;
        int shownBand = -1;
        int shownShape = -1;
        juce::Colour bandColour;
        bool active = false;

        static constexpr int kMinW = 724;
        static constexpr int kH = 145;

        void paint (juce::Graphics&) override;
        void layoutControls (int cell, int inset);
    };
    BandPanel panel;
    void refreshPanel();
    bool panelInUse() const;

    struct AnalyzerPanel : juce::Component
    {
        juce::Label title;
        juce::TextButton closeBtn { "X" };
        juce::ToggleButton onToggle { "Show analyzer" };
        juce::Label sourceLab, blockLab, smoothLab, speedLab;
        RookEQEditor* owner = nullptr;
        static constexpr int kW = int (rookeq::curve::kAnalyzerPanelW);
        static constexpr int kH = int (rookeq::curve::kAnalyzerPanelH);

        void paint (juce::Graphics&) override;
        void resized() override;
    };
    AnalyzerPanel analyzerPanel;
    bool analyzerPanelWanted = false;
    double analyzerPanelAlpha = 0.0;
    void refreshAnalyzerPanel();
    bool analyzerPanelInUse() const;
    bool occludedByChrome (juce::Point<int>) const;

    MeterState inMeter, outMeter;
    juce::Rectangle<int> inMeterArea, outMeterArea;
    static juce::Rectangle<int> meterPeakRow (juce::Rectangle<int> area)
    {
        return { area.getX() - 5, 94, 69, 16 };
    }
    juce::Rectangle<int> meterPaintBounds (juce::Rectangle<int> area) const
    {
        return area.expanded (0, 14).withWidth (area.getWidth() + 44).getUnion (meterPeakRow (area));
    }
    juce::Rectangle<int> meterRepaintBounds (juce::Rectangle<int> area) const
    {
        return meterPaintBounds (area).toFloat().transformedBy (juce::AffineTransform::scale (interfaceScale()))
                                      .getSmallestIntegerContainer();
    }

    struct MeterClickListener : juce::MouseListener
    {
        RookEQEditor& owner;
        explicit MeterClickListener (RookEQEditor& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override
        {
            owner.clearClippingAt (owner.logicalPoint (e.getEventRelativeTo (&owner).position).toInt());
        }
    };
    MeterClickListener meterClickListener { *this };
    bool clearClippingAt (juce::Point<int>);

    struct HintListener : juce::MouseListener
    {
        RookEQEditor& owner;
        explicit HintListener (RookEQEditor& o) : owner (o) {}
        void mouseEnter (const juce::MouseEvent& e) override { owner.hintMouseMoved (e); }
        void mouseMove  (const juce::MouseEvent& e) override { owner.hintMouseMoved (e); }
        void mouseExit  (const juce::MouseEvent& e) override { owner.hintMouseExited (e); }
        void mouseDown  (const juce::MouseEvent& e) override { owner.hintMouseDown (e); }
    };
    HintListener hintListener { *this };
    void hintMouseMoved (const juce::MouseEvent&);
    void hintMouseExited (const juce::MouseEvent&);
    void hintMouseDown (const juce::MouseEvent&);
    struct HintPopup : juce::Component
    {
        void setText (const juce::String&);
        void paint (juce::Graphics&) override;
        juce::Colour cardColour { juce::Colours::black };
        static constexpr int kMaxWidth = 260;
        static constexpr int kPad = 6;
    private:
        juce::TextLayout layout;
    };
    HintPopup hint;
    juce::Component* hintTarget = nullptr;
    int hintDwellTicks = 0;
    juce::String hintPendingText;
    juce::Point<int> hintScreenPos;

    RookEQProcessor& processorRef;
    std::array<rookeq::BandDesign, RookEQProcessor::numBands> displayDesigns {};
    std::array<rookeq::BandDesign, RookEQProcessor::numBands> liveDisplayDesigns {};
    bool anyLiveDynamicsActive = false;
    double displaySampleRate = 48000.0;
    int offPreviewBand = -1;
    rookeq::BandDesign offPreviewDesign {};
    std::uint64_t lastDisplayFingerprint = 0;
    bool lastDisplayFingerprintValid = false;
    std::uint64_t lastCurveVisualFingerprint = 0;
    bool lastCurveVisualFingerprintValid = false;
    int rangeStep = 0;
    double displayRangeDb = 30.0;
    // Ignore setup resizes until the saved window size has been restored.
    bool storeWindowState = false;
    int wantW = 0, wantH = 0;
    int interfaceScalePercent = 100;
    float interfaceScale() const noexcept { return float (interfaceScalePercent) / 100.0f; }
    juce::Rectangle<int> logicalBounds() const noexcept;
    juce::Point<float> logicalPoint (juce::Point<float>) const noexcept;
    void setInterfaceScalePercent (int);
    void applyInterfaceScaleToChildren();
    int settleTicks = 6;
   #if ROOKEQ_ENABLE_LOGGING
    std::uint64_t lastWrittenParamFingerprint = 0;
    bool lastWrittenParamFingerprintValid = false;
    int ticksSinceLog = 0;
    bool loggedLayout = false;
   #endif
    void resetAllParameters();
    void applyTheme();
    void chooseTheme (int);
    void syncThemePreference();
    static juce::File themePreferenceSettingsFile();
    static int readThemePreference (const juce::File&);
    static bool writeThemePreference (const juce::File&, int);
    rookeq::RookEQLookAndFeel lookAndFeel;

    juce::ComboBox themeBox, scaleBox;
    const juce::File themePreferenceFile;
    int preferredThemeId = -1;
    int themePreferenceTicks = 0;
    int editorThemeId = 0;
    const std::vector<double>& pixelFreqs (juce::Rectangle<int> a) const;
    mutable std::vector<double> pixelFreqCache;
    mutable int pixelFreqX0 = 0, pixelFreqW = 0;
    juce::Path crestPath;

    IconButton bypass;
    IconButton linearPhase;
    std::unique_ptr<ButtonAttach> linearPhaseAtt;
    juce::ComboBox saturationStyle;
    juce::Slider saturationDrive;
    std::unique_ptr<ComboAttach> saturationStyleAtt;
    std::unique_ptr<SliderAttach> saturationDriveAtt;
    IconButton resetButton;
    IconGlyphButton undoButton, redoButton;
    IconButton comparisonAButton, copyComparisonButton, comparisonBButton;
    int copyFeedbackTicks = 0;
    IconButton previousPresetButton, nextPresetButton, settingsButton;
    PresetButton presetBtn;
    juce::Rectangle<int> taglineArea;
    void refreshPresetName();
    std::unique_ptr<juce::FileChooser> presetChooser;
    void savePreset();
    bool writePresetFile (const juce::File&);
    void showPresetMenu();
    void showSettingsMenu();
    void pollUpdates();
    rookeq::UpdateChecker* updates = nullptr;
    bool awaitingUpdate = false;
    juce::HyperlinkButton updateLink;
    juce::ScopedMessageBox updateMessage;
    void exportDiagnosticReport();
    void reportProblem();
    std::unique_ptr<juce::AlertWindow> problemDialog;
    std::unique_ptr<juce::FileChooser> diagnosticChooser;
    bool diagnosticExportBusy = false;
    juce::ScopedMessageBox diagnosticMessage;
    void browsePreset (int direction);
    void loadPreset();
    bool loadPresetFile (const juce::File&, bool addToRecent = true);
    static juce::PropertiesFile::Options recentPresetOptions();
    juce::File recentPresetSettings = recentPresetOptions().getDefaultFile();
    static juce::RecentlyOpenedFilesList readRecentPresets (const juce::File&);
    static bool rememberRecentPreset (const juce::File&, const juce::File&);
    static juce::File presetDirectory();
    std::array<IconButton, 3> modeButtons;
    IconButton monoTag;
    int lastInputChannels = -1;
    void setEditorViewMode (int mode);
    juce::Slider inGain, outGain;
    juce::Label inLabel, outLabel;
    std::unique_ptr<ButtonAttach> bypassAtt;
    std::unique_ptr<SliderAttach> inAtt, outAtt;

    juce::ComboBox analyzerSource, analyzerBlock, analyzerSmooth, analyzerSpeed;
    juce::ToggleButton analyzerFreeze { "Freeze" };
    juce::ToggleButton analyzerHold { "Hold" };
    juce::ComboBox analyzerHoldTime;
    juce::ComboBox rangeBox;

    const rookeq::Theme& theme() const noexcept
    {
        return rookeq::themeById (editorThemeId);
    }

    double xWarp() const noexcept { return rookeq::curve::kGaugeAxisWarp; }
    double axisBottomWeight() const noexcept { return rookeq::curve::kZeroDbBottomWeight; }
    double dbToY (double db, juce::Rectangle<int> a, double range) const
    { return rookeq::curve::dbToY (db, a.getY(), a.getHeight(), range, axisBottomWeight()); }
    double yToDb (double y, juce::Rectangle<int> a, double range) const
    { return rookeq::curve::yToDb (y, a.getY(), a.getHeight(), range, axisBottomWeight()); }
    void paintConsole (juce::Graphics&);
    void layoutConsole();
    juce::Image consoleChassis;
    int chassisThemeId = -1;
    void updateAnalyzer();
    void drawAnalyzer (juce::Graphics&, juce::Rectangle<int> area) const;
    void resetAnalyzer();
    void syncAnalyzerControls();
    int seenStateReloads = 0;

    std::vector<float>  analyzerBlockBuf, analyzerBlockBufRight;
    std::vector<double> analyzerRe, analyzerIm, analyzerPower, analyzerPowerRight, analyzerBinDb;
    std::vector<double> analyzerAvgPower;
    std::vector<double> analyzerRawDb;
    std::vector<double> analyzerSmoothDb;
    std::vector<double> analyzerTraceDb;
    std::vector<double> analyzerHoldDb;
    std::vector<double> analyzerHoldMaxDb, analyzerHoldDisplayDb;
    std::vector<double> analyzerTraceTailDb, analyzerHoldTailDb;
    std::vector<int>    analyzerHoldDwell;
    std::vector<float>  analyzerCompareBlockBuf, analyzerCompareBlockBufRight;
    std::vector<double> analyzerComparePower, analyzerComparePowerRight;
    std::vector<double> analyzerCompareAvgPower, analyzerCompareBinDb;
    std::vector<double> analyzerCompareRawDb, analyzerCompareSmoothDb;
    std::vector<double> analyzerCompareTraceDb, analyzerCompareTraceTailDb;
    int analyzerColumns = 0;
    int analyzerFirstResolved = 0;
    // A negative initial value arms peak hold on the first frame.
    int analyzerHeldBlock = -1;
    int analyzerHeldSmooth = -1;
    double analyzerHeldRate = 0.0;
    bool analyzerHasFrame = false;
    bool analyzerCompareHasAvg = false;
    bool analyzerCompareHasFrame = false;
    std::uint64_t analyzerLastWritePos = 0;
    int analyzerStallTicks = 0;
    bool analyzerWasStalled = false;
    bool analyzerHasAvg = false;

    struct CurveStaticLayer : juce::Component
    {
        RookEQEditor* owner = nullptr;
        void paint (juce::Graphics& g) override
        {
            g.addTransform (juce::AffineTransform::translation (
                -float (getX()), -float (getY())));
            const auto a = owner->curveArea;
            owner->drawGrid (g, a);
            owner->drawCurve (g, a);
            owner->drawGhost (g, a);
            owner->drawListenRange (g, a);
            owner->drawHandles (g, a);
        }
    };
    CurveStaticLayer curveStaticLayer;

    struct AnalyzerLayer : juce::Component
    {
        RookEQEditor* owner = nullptr;
        void paint (juce::Graphics& g) override
        {
            owner->drawAnalyzer (g, getLocalBounds());
        }
    };
    AnalyzerLayer analyzerLayer;

    juce::Rectangle<int> curveArea;
    juce::Rectangle<int> dashArea;
    juce::Rectangle<int> headerArea;
    juce::Rectangle<float> brandBadgeArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RookEQEditor)
};
