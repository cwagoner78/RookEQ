#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

#include "dsp/BandChain.h"
#include "plugin/Diagnostics.h"
#include "plugin/ProblemReporter.h"
#include "plugin/UpdateChecker.h"
#include "plugin/LevelProbe.h"
#include "plugin/SpectrumTap.h"

namespace rookeq { template <int Bands> class LinearPhase; }

namespace rookeq::routing
{
bool reaperReceiveFeedsSidechain (int sourceChannelFlags, int destinationChannelFlags) noexcept;
}

class RookEQProcessor : public juce::AudioProcessor,
                        private juce::Timer,
                        private juce::AudioProcessorParameter::Listener
{
public:
    static constexpr int numBands = 12;

    RookEQProcessor();
    ~RookEQProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    juce::VST3ClientExtensions* getVST3ClientExtensions() override;

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    // Clear filter history on transport jumps and stops.
    void reset() override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorValueTreeState& state() { return apvts; }
    void beginUndoableEdit (const juce::String& name);
    void endUndoableEdit();
    bool undo();
    bool redo();
    bool canUndo() const { return undoHistory.canUndo(); }
    bool canRedo() const { return undoHistory.canRedo(); }
    juce::String undoDescription() const { return undoHistory.getUndoDescription(); }
    juce::String redoDescription() const { return undoHistory.getRedoDescription(); }
    enum class ComparisonSlot { a = 0, b };
    ComparisonSlot comparisonSlot() const noexcept
    {
        return ComparisonSlot (comparisonSlotValue.load (std::memory_order_relaxed));
    }
    void selectComparisonSlot (ComparisonSlot);
    void copyComparisonAtoB();
    rookeq::UpdateChecker& updateChecker()
    {
        if (! updates) updates.emplace();
        return updates->get();
    }
    rookeq::Diagnostics& diagnostics() { return diags; }
    rookeq::ProblemReporter& problemReporter()
    {
        if (reporter == nullptr) reporter = std::make_unique<rookeq::ProblemReporter> (diags);
        return *reporter;
    }
    rookeq::LevelProbe& inputLevels()  { return inProbe; }
    rookeq::LevelProbe& outputLevels() { return outProbe; }
    rookeq::LevelProbe& sidechainLevels() { return sidechainProbe; }

    enum class AnalyzerSource { post = 0, pre, prePost, sidechain, count };
    rookeq::SpectrumTap& postAnalyzerTap() { return postSpecTap; }
    rookeq::SpectrumTap& preAnalyzerTap() { return preSpecTap; }
    rookeq::SpectrumTap& sidechainAnalyzerTap() { return sidechainSpecTap; }
    bool sidechainAnalyzerAvailable() const noexcept;

    struct Defaults
    {
        static constexpr int analyzerOn = 1;
        static constexpr int analyzerBlock = 2;     // spectrum::sizeForIndex
        static constexpr int analyzerSmooth = 0;    // Off, 1/12, 1/6 or 1/3 octave
        static constexpr int analyzerSpeed = 2;
        static constexpr int analyzerHold = 1;
        static constexpr int analyzerHoldTime = 0;  // spectrum::kHoldTimeSeconds
        static constexpr int analyzerSource = int (AnalyzerSource::post);
        static constexpr int editorWidth = 1180;
        static constexpr int editorHeight = 620;
        static constexpr int editorView = 0;
        static constexpr int editorRangeStep = 0;   // 30, 12, 6 or 3 dB
        static constexpr int editorScalePercent = 100;
        static constexpr int themeId = 0;
    };

    std::atomic<int> analyzerOn { Defaults::analyzerOn };
    std::atomic<int> analyzerBlock { Defaults::analyzerBlock };
    std::atomic<int> analyzerSmooth { Defaults::analyzerSmooth };
    std::atomic<int> analyzerSpeed { Defaults::analyzerSpeed };
    std::atomic<int> analyzerHold { Defaults::analyzerHold };
    std::atomic<int> analyzerHoldTime { Defaults::analyzerHoldTime };
    std::atomic<int> analyzerSource { Defaults::analyzerSource };

    std::atomic<int> stateReloads { 0 };

    juce::String presetName() const
    {
        const juce::ScopedLock sl (presetNameLock);
        return presetNameValue;
    }
    juce::File presetFile() const
    {
        const juce::ScopedLock sl (presetNameLock);
        return presetFileValue;
    }
    void setPresetName (const juce::String& n, const juce::File& file = {})
    {
        const juce::ScopedLock sl (presetNameLock);
        presetNameValue = n;
        presetFileValue = file;
    }
    struct PresetReferenceSnapshot
    {
        juce::String name;
        juce::File file;
        uint64_t fingerprint = 0;
        bool valid = false;
        bool modified = false;
    };
    PresetReferenceSnapshot presetReferenceSnapshot() const;
    void restorePresetReference (const PresetReferenceSnapshot&);
    void markPresetReference (const juce::String& name, const juce::File& file = {});
    void updatePresetModifiedState();
    bool presetModified() const noexcept
    {
        return presetModifiedValue.load (std::memory_order_relaxed);
    }

    std::atomic<int> auditionBand { -1 };
    // -1 disables band listen.
    std::atomic<int> listenBand { -1 };

    std::atomic<int> editorWidth { Defaults::editorWidth };
    std::atomic<int> editorHeight { Defaults::editorHeight };
    std::atomic<int> editorView { Defaults::editorView };
    std::atomic<int> editorRangeStep { Defaults::editorRangeStep };
    std::atomic<int> editorScalePercent { Defaults::editorScalePercent };
    std::atomic<int> themeId { Defaults::themeId };

    double magnitudeDb (double f) const noexcept { return chain.magnitudeDb (f); }

    float liveDynamicOffsetDb (int band) const noexcept { return chain.liveDynamicOffsetDb (band); }
    float liveDynamicEnvelopeDb (int band) const noexcept { return chain.liveDynamicEnvelopeDb (band); }

private:
    friend class RookEQStateUndoAction;
    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int parameterIndex, bool gestureIsStarting) override;
    // Save destinations belong to local undo history only. Host and preset data cannot supply paths.
    struct UndoState
    {
        juce::MemoryBlock data;
        PresetReferenceSnapshot preset;
    };
    void restoreUndoState (const UndoState& state, const UndoState& from);
    juce::ValueTree soundState();
    uint64_t soundStateFingerprint (bool legacy = false) const noexcept;
    void captureActiveComparisonState();
    void restoreComparisonState (const juce::ValueTree& state);

    juce::String presetNameValue;
    juce::File presetFileValue;
    juce::CriticalSection presetNameLock;
    std::atomic<uint64_t> presetReferenceFingerprint { 0 };
    std::atomic<bool> presetReferenceValid { false };
    std::atomic<bool> presetStateChanged { false };
    std::atomic<bool> presetModifiedValue { false };

    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    void pullParameters();

    juce::AudioProcessorValueTreeState apvts;
    juce::UndoManager undoHistory { 8 * 1024 * 1024, 30 };
    UndoState undoBefore;
    juce::String undoActionName;
    int undoCaptureDepth = 0;
    bool restoringUndoState = false;
    struct ComparisonStateStore;
    std::unique_ptr<ComparisonStateStore> comparisonStore;
    std::atomic<int> comparisonSlotValue { int (ComparisonSlot::a) };
    std::optional<juce::SharedResourcePointer<rookeq::UpdateChecker>> updates;
    rookeq::Diagnostics diags;
    std::unique_ptr<rookeq::ProblemReporter> reporter;
    rookeq::LevelProbe inProbe, outProbe, sidechainProbe;
    rookeq::SpectrumTap postSpecTap, preSpecTap, sidechainSpecTap;
    std::atomic<bool> sidechainSpecAvailable { false };
    struct HostRoutingProbe;
    std::unique_ptr<HostRoutingProbe> hostRoutingProbe;
    rookeq::BandChain<numBands, 2> chain;

    struct BandParams
    {
        std::atomic<float>* enabled = nullptr;
        std::atomic<float>* shape = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* place = nullptr;
        std::atomic<float>* dynOn = nullptr;
        std::atomic<float>* dynThreshold = nullptr;
        std::atomic<float>* dynAttack = nullptr;
        std::atomic<float>* dynRelease = nullptr;
        std::atomic<float>* dynKnee = nullptr;
        std::atomic<float>* dynExternal = nullptr;
    };
    BandParams params[numBands];
    std::atomic<float>* inputGain = nullptr;
    std::atomic<float>* outputGain = nullptr;
    std::atomic<float>* bypass = nullptr;
    juce::AudioProcessorParameter* bypassParam = nullptr;

    static constexpr int kMaxSplitChans = 8;
    static constexpr double kTrimRampSeconds = 0.015;

    void processAudio (juce::AudioBuffer<float>& buffer, bool bypassed);
    void processChunk (juce::AudioBuffer<float>& buffer, bool bypassed);

    void timerCallback() override;
    void applyPhaseLatency (int samples, bool resume);
    int saturationDelay() const noexcept;
    std::atomic<float>* linearPhase = nullptr;
    std::atomic<float>* saturationStyle = nullptr;
    std::atomic<float>* saturationDrive = nullptr;
    std::unique_ptr<rookeq::LinearPhase<numBands>> phase;
    std::atomic<int> availableDelay { 0 }, appliedDelay { 0 };
    static constexpr juce::uint32 phaseIdleMs = 100;
    std::atomic<juce::uint32> lastAudioAt { 0 };
    std::atomic<bool> phaseReady { true }, startAtEndpoint { true };
    bool firstBlock = true;
    int preparedState = 0;
    bool blockLinear = false, blockSaturation = false;

    int preparedBlock = 0;
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> auditionBuffer;
    juce::AudioBuffer<float> listenBuffer;
    int listenActive = -1;
    float listenMix = 0.0f;
    int auditionActive = -1;
    float auditionMix = 0.0f;
    float bypassMix = 0.0f;
    bool chainSilenced = false;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> inputTrim { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputTrim { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RookEQProcessor)
};
