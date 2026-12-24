#include "plugin/PluginProcessor.h"
#include "plugin/CurveMap.h"
#include "plugin/PluginEditor.h"
#include "plugin/ValueFormat.h"

#include "dsp/LinearPhase.h"

#include <pluginterfaces/base/funknown.h>

#include <cstring>

using namespace rookeq;

namespace rookeq::routing
{
bool reaperReceiveFeedsSidechain (int sourceChannelFlags, int destinationChannelFlags) noexcept
{
    if (sourceChannelFlags < 0)
        return false;

    const int destination = destinationChannelFlags & 1023;
    const int widthCode = sourceChannelFlags >> 10;
    const int channels = widthCode == 0 ? 2 : widthCode == 1 ? 1 : widthCode * 2;
    return destination < 4 && destination + channels > 2;
}
}

namespace
{
    class ReaperHostApplication : public Steinberg::FUnknown
    {
    public:
        virtual void* PLUGIN_API getReaperApi (Steinberg::CStringA) = 0;
        virtual void* PLUGIN_API getReaperParent (Steinberg::uint32) = 0;
        virtual void* PLUGIN_API reaperExtended (Steinberg::uint32, void*, void*, void*) = 0;
    };

    constexpr Steinberg::TUID reaperHostApplicationId =
        INLINE_UID (0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);

    const juce::StringArray shapeNames { "Bell", "Low Shelf", "High Shelf", "Tilt Shelf",
                                         "Notch", "Band Pass", "HP", "LP" };

    juce::String bandPrefix (int i) { return "b" + juce::String (i + 1) + "_"; }

    constexpr int kMaxStateBytes     = 8 * 1024 * 1024;
    constexpr int kMaxStateTextBytes = 8 * 1024 * 1024;
    constexpr int kMaxStateDepth     = 64;
    constexpr int kJuceXmlMagic      = 0x21324356;   // AudioProcessor::magicXmlNumber
    const juce::Identifier kComparisonType { "ROOKEQ_COMPARISON" };
    const juce::Identifier kComparisonAType { "A" };
    const juce::Identifier kComparisonBType { "B" };

    void removeNonFiniteParameterValues (juce::ValueTree tree)
    {
        // JUCE jlimit passes NaN through.
        if (tree.hasProperty ("value")
            && ! std::isfinite (double (tree.getProperty ("value"))))
            tree.removeProperty ("value", nullptr);

        for (auto child : tree)
            removeNonFiniteParameterValues (child);
    }

    // Bound nesting before JUCE's recursive XML parser runs.
    bool nestingIsSane (const juce::String& text) noexcept
    {
        int depth = 0;
        auto p = text.getCharPointer();

        while (! p.isEmpty())
        {
            if (*p != '<') { ++p; continue; }
            ++p;

            if (*p == '?' || *p == '!')
            {
                while (! p.isEmpty() && *p != '>') ++p;
                continue;
            }

            const bool closing = (*p == '/');
            if (closing) ++p;

            // A quoted "/>" does not close the tag.
            int lastMeaningful = 0;
            while (! p.isEmpty() && *p != '>')
            {
                if (*p == '"' || *p == '\'')
                {
                    const auto quote = *p;
                    ++p;
                    while (! p.isEmpty() && *p != quote) ++p;
                    if (p.isEmpty()) break;
                    lastMeaningful = 0;
                }
                else if (*p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
                {
                    lastMeaningful = *p;
                }
                ++p;
            }

            const bool selfClosing = (lastMeaningful == '/');

            if (closing)
                --depth;
            else if (! selfClosing && ++depth > kMaxStateDepth)
                return false;
        }

        return true;
    }

    juce::String stateTextWithinLimits (const void* data, int sizeInBytes)
    {
        if (data == nullptr || sizeInBytes <= 8 || sizeInBytes > kMaxStateBytes)
            return {};

        const auto* bytes = static_cast<const char*> (data);
        if (juce::ByteOrder::littleEndianInt (data) != juce::uint32 (kJuceXmlMagic))
            return {};

        const int stringLength = int (juce::ByteOrder::littleEndianInt (bytes + 4));
        if (stringLength <= 0)
            return {};

        const int len = juce::jmin (sizeInBytes - 8, stringLength);
        if (len > kMaxStateTextBytes)
            return {};

        return juce::String::fromUTF8 (bytes + 8, len);
    }

    constexpr float kSilenceDb = -72.0f;

    float gainFromDb (float db) noexcept
    {
        return db <= kSilenceDb + 0.01f ? 0.0f : juce::Decibels::decibelsToGain (db);
    }

    float defaultFreq (int i)
    {
        static const float f[] = { 20.0f, 100.0f, 400.0f, 1000.0f,
                                   2500.0f, 5000.0f, 10000.0f, 20000.0f };
        return f[i % 8];
    }

    int defaultShape (int i)
    {
        static const int s[] = { 6, 1, 0, 0, 0, 0, 2, 7 };
        return s[i % 8];
    }
}

struct RookEQProcessor::HostRoutingProbe final : juce::VST3ClientExtensions
{
    ~HostRoutingProbe() override
    {
        if (reaperHost != nullptr)
            reaperHost->release();
    }

    void setIHostApplication (Steinberg::FUnknown* host) override
    {
        if (reaperHost != nullptr)
            reaperHost->release();
        reaperHost = nullptr;
        getTrackNumSends = nullptr;
        getTrackSendInfoValue = nullptr;

        if (host == nullptr)
            return;

        void* queried = nullptr;
        if (host->queryInterface (reaperHostApplicationId, &queried) != Steinberg::kResultOk)
            return;

        reaperHost = static_cast<ReaperHostApplication*> (queried);
        getTrackNumSends = reinterpret_cast<GetTrackNumSends> (
            reaperHost->getReaperApi ("GetTrackNumSends"));
        getTrackSendInfoValue = reinterpret_cast<GetTrackSendInfoValue> (
            reaperHost->getReaperApi ("GetTrackSendInfo_Value"));
    }

    std::optional<bool> hasSidechainReceive() const noexcept
    {
        if (reaperHost == nullptr || getTrackNumSends == nullptr || getTrackSendInfoValue == nullptr)
            return std::nullopt;

        auto* track = reaperHost->getReaperParent (1);
        if (track == nullptr)
            return std::nullopt;

        const int receives = getTrackNumSends (track, -1);
        for (int receive = 0; receive < receives; ++receive)
        {
            const int source = int (getTrackSendInfoValue (track, -1, receive, "I_SRCCHAN"));
            const int destination = int (getTrackSendInfoValue (track, -1, receive, "I_DSTCHAN"));
            if (rookeq::routing::reaperReceiveFeedsSidechain (source, destination))
                return true;
        }
        return false;
    }

private:
    using GetTrackNumSends = int (*) (void*, int);
    using GetTrackSendInfoValue = double (*) (void*, int, int, const char*);

    ReaperHostApplication* reaperHost = nullptr;
    GetTrackNumSends getTrackNumSends = nullptr;
    GetTrackSendInfoValue getTrackSendInfoValue = nullptr;
};

class RookEQStateUndoAction final : public juce::UndoableAction
{
public:
    RookEQStateUndoAction (RookEQProcessor& ownerIn, RookEQProcessor::UndoState beforeIn,
                           RookEQProcessor::UndoState afterIn)
        : owner (ownerIn), before (std::move (beforeIn)), after (std::move (afterIn)) {}

    bool perform() override
    {
        if (firstPerform)
        {
            firstPerform = false;
            return true;
        }
        owner.restoreUndoState (after, before);
        return true;
    }

    bool undo() override
    {
        owner.restoreUndoState (before, after);
        return true;
    }

    int getSizeInUnits() override
    {
        return int (juce::jmin (size_t (std::numeric_limits<int>::max()),
                                before.data.getSize() + after.data.getSize()));
    }

private:
    RookEQProcessor& owner;
    RookEQProcessor::UndoState before, after;
    bool firstPerform = true;
};

struct RookEQProcessor::ComparisonStateStore
{
    std::array<juce::ValueTree, 2> states;
    juce::CriticalSection lock;
};

juce::AudioProcessorValueTreeState::ParameterLayout RookEQProcessor::makeLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    auto gainRange = [] {
        NormalisableRange<float> r (kSilenceDb, 10.0f, 0.01f);
        r.setSkewForCentre (-12.0f);
        return r;
    };
    auto freqText  = [] (float v, int) { return String (format::frequency (double (v))); };
    auto bandDbText = [] (float v, int) { return String (format::decibels (double (v))); };
    auto qText     = [] (float v, int) { return String (format::q (double (v))); };
    auto msText    = [] (float v, int) { return String (format::milliseconds (double (v))); };

    auto gainText = [] (float v, int) {
        return v <= kSilenceDb + 0.01f ? String ("-inf dB")
                                       : String (format::decibels (double (v))) + " dB";
    };

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "ingain", 1 }, "Input Gain", gainRange(), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (gainText)));
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "outgain", 1 }, "Output Gain", gainRange(), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (gainText)));

    for (int i = 0; i < numBands; ++i)
    {
        const auto p = bandPrefix (i);
        const auto n = "Band " + String (i + 1) + " ";

        layout.add (std::make_unique<AudioParameterBool> (
            ParameterID { p + "on", 1 }, n + "On", false));

        layout.add (std::make_unique<AudioParameterChoice> (
            ParameterID { p + "shape", 1 }, n + "Shape", shapeNames, defaultShape (i)));

        NormalisableRange<float> freqRange (static_cast<float> (rookeq::curve::kMinF),
                                            static_cast<float> (rookeq::curve::kMaxF));
        freqRange.setSkewForCentre (1000.0f);
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "freq", 1 }, n + "Freq", freqRange, defaultFreq (i),
            AudioParameterFloatAttributes().withStringFromValueFunction (freqText)));

        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "gain", 1 }, n + "Gain",
            NormalisableRange<float> (-30.0f, 30.0f, 0.01f), float (rookeq::kDefaultGainDb),
            AudioParameterFloatAttributes().withStringFromValueFunction (bandDbText)));

        NormalisableRange<float> qRange (0.025f, 40.0f);
        qRange.setSkewForCentre (1.0f);
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "q", 1 }, n + "Q", qRange, float (rookeq::kDefaultQ),
            AudioParameterFloatAttributes().withStringFromValueFunction (qText)));

        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "slope", 1 }, n + "Slope",
            NormalisableRange<float> (6.0f, 96.0f, 6.0f), float (rookeq::kDefaultSlopeDbPerOct)));

        layout.add (std::make_unique<AudioParameterChoice> (
            ParameterID { p + "place", 1 }, n + "Placement",
            StringArray { "Stereo", "Mid", "Side" }, 0));

        layout.add (std::make_unique<AudioParameterBool> (
            ParameterID { p + "dynon", 1 }, n + "Dynamics On", false));
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "dynthresh", 1 }, n + "Dyn Threshold",
            NormalisableRange<float> (-48.0f, -6.0f, 0.01f), float (rookeq::kDefaultDynThresholdDb),
            AudioParameterFloatAttributes().withStringFromValueFunction (bandDbText)));
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "dynattack", 1 }, n + "Dyn Attack",
            NormalisableRange<float> (0.1f, 200.0f, 0.01f), float (rookeq::kDefaultDynAttackMs),
            AudioParameterFloatAttributes().withStringFromValueFunction (msText)));
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "dynrelease", 1 }, n + "Dyn Release",
            NormalisableRange<float> (1.0f, 1000.0f, 0.01f), float (rookeq::kDefaultDynReleaseMs),
            AudioParameterFloatAttributes().withStringFromValueFunction (msText)));
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { p + "dynknee", 1 }, n + "Dyn Knee",
            NormalisableRange<float> (0.0f, 24.0f, 0.01f), float (rookeq::kDefaultDynKneeDb),
            AudioParameterFloatAttributes().withStringFromValueFunction (bandDbText)));
        layout.add (std::make_unique<AudioParameterBool> (
            ParameterID { p + "dynext", 1 }, n + "Dyn External Sidechain", false));
    }
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "linearPhase", 2 }, "Lin Phase", false));
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { "saturationStyle", 3 }, "Output Saturation", StringArray { "Off", "Round", "Warm", "Edge" }, 0));
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "saturationDrive", 3 }, "Saturation Drive", NormalisableRange<float> (0, 12, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (v, 1) + " dB"; })));
    return layout;
}

RookEQProcessor::RookEQProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "ROOKEQ", makeLayout())
{
    hostRoutingProbe = std::make_unique<HostRoutingProbe>();
    for (int i = 0; i < numBands; ++i)
    {
        const auto p = bandPrefix (i);
        params[i].enabled = apvts.getRawParameterValue (p + "on");
        params[i].shape   = apvts.getRawParameterValue (p + "shape");
        params[i].freq    = apvts.getRawParameterValue (p + "freq");
        params[i].gain    = apvts.getRawParameterValue (p + "gain");
        params[i].q       = apvts.getRawParameterValue (p + "q");
        params[i].slope   = apvts.getRawParameterValue (p + "slope");
        params[i].place   = apvts.getRawParameterValue (p + "place");
        params[i].dynOn        = apvts.getRawParameterValue (p + "dynon");
        params[i].dynThreshold  = apvts.getRawParameterValue (p + "dynthresh");
        params[i].dynAttack     = apvts.getRawParameterValue (p + "dynattack");
        params[i].dynRelease    = apvts.getRawParameterValue (p + "dynrelease");
        params[i].dynKnee       = apvts.getRawParameterValue (p + "dynknee");
        params[i].dynExternal   = apvts.getRawParameterValue (p + "dynext");
    }
    inputGain  = apvts.getRawParameterValue ("ingain");
    outputGain = apvts.getRawParameterValue ("outgain");
    bypass = apvts.getRawParameterValue ("bypass");
    bypassParam = apvts.getParameter ("bypass");
    linearPhase = apvts.getRawParameterValue ("linearPhase");
    saturationStyle = apvts.getRawParameterValue ("saturationStyle");
    saturationDrive = apvts.getRawParameterValue ("saturationDrive");

    for (auto* parameter : getParameters())
        parameter->addListener (this);

    comparisonStore = std::make_unique<ComparisonStateStore>();
    comparisonStore->states[0] = soundState();
    comparisonStore->states[1] = comparisonStore->states[0].createCopy();
    presetReferenceFingerprint.store (soundStateFingerprint(), std::memory_order_relaxed);
    presetReferenceValid.store (true, std::memory_order_relaxed);
   #if ROOKEQ_ENABLE_LOGGING
    if (juce::PluginHostType::getPluginLoadedAs() != wrapperType_Undefined)
    {
        rookeq::Diagnostics::Parameters observed;
        for (auto* parameter : getParameters())
            if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter))
                observed.emplace_back (identified->paramID, apvts.getRawParameterValue (identified->paramID));
        diags.start (std::move (observed));
    }
   #endif
}

juce::VST3ClientExtensions* RookEQProcessor::getVST3ClientExtensions()
{
    return hostRoutingProbe.get();
}

bool RookEQProcessor::sidechainAnalyzerAvailable() const noexcept
{
    const auto* sidechainBus = getBus (true, 1);
    const bool busAvailable = sidechainBus != nullptr
        && sidechainBus->isEnabled()
        && sidechainSpecAvailable.load (std::memory_order_relaxed);

    if (const auto routed = hostRoutingProbe->hasSidechainReceive())
        return busAvailable && *routed;
    return busAvailable;
}

RookEQProcessor::~RookEQProcessor()
{
    stopTimer();
    reporter.reset();
    diags.stop();
    for (auto* parameter : getParameters())
        parameter->removeListener (this);
}

void RookEQProcessor::beginUndoableEdit (const juce::String& name)
{
    if (restoringUndoState)
        return;
    if (undoCaptureDepth++ == 0)
    {
        undoBefore.preset = presetReferenceSnapshot();
        getStateInformation (undoBefore.data);
        undoActionName = name;
    }
}

void RookEQProcessor::endUndoableEdit()
{
    if (restoringUndoState || undoCaptureDepth <= 0)
        return;
    if (--undoCaptureDepth != 0)
        return;

    UndoState after;
    after.preset = presetReferenceSnapshot();
    getStateInformation (after.data);
    const bool changed = after.preset.file != undoBefore.preset.file || after.data != undoBefore.data;
    if (changed)
    {
        undoHistory.beginNewTransaction (undoActionName);
        undoHistory.perform (new RookEQStateUndoAction (*this, std::move (undoBefore),
                                                        std::move (after)));
    }
    undoBefore = {};
    undoActionName.clear();
}

void RookEQProcessor::parameterGestureChanged (int parameterIndex, bool gestureIsStarting)
{
    if (restoringUndoState)
        return;
    if (gestureIsStarting)
    {
        const auto* p = getParameters()[parameterIndex];
        beginUndoableEdit ("Edit " + p->getName (64));
    }
    else
    {
        endUndoableEdit();
    }
}

void RookEQProcessor::parameterValueChanged (int, float)
{
    presetStateChanged.store (true, std::memory_order_relaxed);
}

void RookEQProcessor::restoreUndoState (const UndoState& state, const UndoState& from)
{
    const juce::ScopedValueSetter<bool> restoring (restoringUndoState, true);
    // Ordinary parameter edits must keep a more recent Save or Save As destination.
    const bool presetChanged = state.preset.file != from.preset.file || state.preset.name != from.preset.name
                            || state.preset.fingerprint != from.preset.fingerprint;
    const auto reference = presetChanged ? state.preset : presetReferenceSnapshot();
    for (auto* parameter : getParameters())
        parameter->beginChangeGesture();
    const int previous = stateReloads.load();
    setStateInformation (state.data.getData(), int (state.data.getSize()));
    if (stateReloads.load() == previous + 1)
    {
        restorePresetReference (reference);
        presetStateChanged.store (true, std::memory_order_relaxed);
        updatePresetModifiedState();
    }
    for (auto* parameter : getParameters())
        parameter->endChangeGesture();
}

bool RookEQProcessor::undo()
{
    return undoCaptureDepth == 0 && undoHistory.undo();
}

bool RookEQProcessor::redo()
{
    return undoCaptureDepth == 0 && undoHistory.redo();
}

juce::ValueTree RookEQProcessor::soundState()
{
    auto tree = apvts.copyState();
    tree.removeAllProperties (nullptr);
    return tree;
}

uint64_t RookEQProcessor::soundStateFingerprint (bool legacy) const noexcept
{
    uint64_t hash = 14695981039346656037ull;
    const auto* phaseParam = apvts.getParameter ("linearPhase");
    const auto* styleParam = apvts.getParameter ("saturationStyle");
    const auto* driveParam = apvts.getParameter ("saturationDrive");
    // Keep released fingerprints when both saturation controls are at their defaults.
    const bool omitDefaults = legacy || (styleParam->getValue() == 0 && driveParam->getValue() == 0);
    for (auto* parameter : getParameters())
    {
        const float value = parameter->getValue();
        if (omitDefaults && value == 0 && (parameter == phaseParam || parameter == styleParam || parameter == driveParam))
            continue;
        uint32_t bits = 0;
        static_assert (sizeof (bits) == sizeof (value));
        std::memcpy (&bits, &value, sizeof (bits));
        for (int byte = 0; byte < 4; ++byte)
        {
            hash ^= uint8_t (bits >> (byte * 8));
            hash *= 1099511628211ull;
        }
    }
    return hash;
}

RookEQProcessor::PresetReferenceSnapshot RookEQProcessor::presetReferenceSnapshot() const
{
    PresetReferenceSnapshot snapshot;
    const juce::ScopedLock sl (presetNameLock);
    snapshot.name = presetNameValue;
    snapshot.file = presetFileValue;
    snapshot.fingerprint = presetReferenceFingerprint.load (std::memory_order_relaxed);
    snapshot.valid = presetReferenceValid.load (std::memory_order_relaxed);
    snapshot.modified = presetModifiedValue.load (std::memory_order_relaxed);
    return snapshot;
}

void RookEQProcessor::restorePresetReference (const PresetReferenceSnapshot& snapshot)
{
    setPresetName (snapshot.name, snapshot.file);
    presetReferenceFingerprint.store (snapshot.fingerprint, std::memory_order_relaxed);
    presetReferenceValid.store (snapshot.valid, std::memory_order_relaxed);
    presetModifiedValue.store (snapshot.modified, std::memory_order_relaxed);
    presetStateChanged.store (false, std::memory_order_relaxed);
}

void RookEQProcessor::markPresetReference (const juce::String& name, const juce::File& file)
{
    setPresetName (name, file);
    presetReferenceFingerprint.store (soundStateFingerprint(), std::memory_order_relaxed);
    presetReferenceValid.store (true, std::memory_order_relaxed);
    presetModifiedValue.store (false, std::memory_order_relaxed);
    presetStateChanged.store (false, std::memory_order_relaxed);
}

void RookEQProcessor::updatePresetModifiedState()
{
    if (! presetStateChanged.exchange (false, std::memory_order_relaxed))
        return;
    const bool modified = ! presetReferenceValid.load (std::memory_order_relaxed)
        || soundStateFingerprint()
            != presetReferenceFingerprint.load (std::memory_order_relaxed);
    presetModifiedValue.store (modified, std::memory_order_relaxed);
}

void RookEQProcessor::captureActiveComparisonState()
{
    auto current = soundState();
    const juce::ScopedLock sl (comparisonStore->lock);
    comparisonStore->states[size_t (comparisonSlotValue.load (std::memory_order_relaxed))]
        = std::move (current);
}

void RookEQProcessor::restoreComparisonState (const juce::ValueTree& stateToRestore)
{
    if (! stateToRestore.isValid() || ! stateToRestore.hasType (apvts.state.getType()))
        return;

    const juce::ScopedValueSetter<bool> restoring (restoringUndoState, true);
    for (auto* parameter : getParameters())
        parameter->beginChangeGesture();
    apvts.replaceState (stateToRestore.createCopy());
    for (auto* parameter : getParameters())
        parameter->endChangeGesture();
}

void RookEQProcessor::selectComparisonSlot (ComparisonSlot slot)
{
    const int target = int (slot);
    const int currentSlot = comparisonSlotValue.load (std::memory_order_relaxed);
    if (target == currentSlot || undoCaptureDepth != 0)
        return;

    beginUndoableEdit (target == 0 ? "Switch to A" : "Switch to B");
    auto current = soundState();
    juce::ValueTree targetState;
    {
        const juce::ScopedLock sl (comparisonStore->lock);
        comparisonStore->states[size_t (currentSlot)] = std::move (current);
        targetState = comparisonStore->states[size_t (target)].createCopy();
    }
    comparisonSlotValue.store (target, std::memory_order_relaxed);
    restoreComparisonState (targetState);
    endUndoableEdit();
}

void RookEQProcessor::copyComparisonAtoB()
{
    if (undoCaptureDepth != 0)
        return;

    beginUndoableEdit ("Copy A to B");
    const int activeSlot = comparisonSlotValue.load (std::memory_order_relaxed);
    auto current = soundState();
    juce::ValueTree copiedState;
    {
        const juce::ScopedLock sl (comparisonStore->lock);
        comparisonStore->states[size_t (activeSlot)] = std::move (current);
        copiedState = comparisonStore->states[size_t (ComparisonSlot::a)].createCopy();
        comparisonStore->states[size_t (ComparisonSlot::b)] = copiedState.createCopy();
    }
    if (activeSlot == int (ComparisonSlot::b))
        restoreComparisonState (copiedState);
    endUndoableEdit();
}

void RookEQProcessor::applyPhaseLatency (int samples, bool resume)
{
    if (appliedDelay.load() == samples)
        return;
    startAtEndpoint.store (resume);
    appliedDelay.store (samples);
    setLatencySamples (samples);
}

int RookEQProcessor::saturationDelay() const noexcept
{
    return saturationStyle->load() > 0.5f ? OutputSaturation::latency : 0;
}

void RookEQProcessor::timerCallback()
{
    const int delay = availableDelay.load();
    if (delay == 0)
        return;
    const auto last = lastAudioAt.load();
    const bool idle = juce::Time::getMillisecondCounter() - last >= phaseIdleMs;
    const bool linear = linearPhase->load() > 0.5f;
    const bool ready = phaseReady.load() || idle || appliedDelay.load() >= delay;
    applyPhaseLatency ((linear && ready ? delay : 0) + saturationDelay(), idle);
}

void RookEQProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    preparedState = stateReloads.load();
    pullParameters();
    const int maxBlock = juce::jmax (64, samplesPerBlock);
    preparedBlock = maxBlock;
    chain.prepare (sampleRate, maxBlock);

    availableDelay.store (0);
    phase = std::make_unique<rookeq::LinearPhase<numBands>> (sampleRate, maxBlock);

    dryBuffer.setSize (2, maxBlock, false, true, true);
    auditionBuffer.setSize (2, maxBlock, false, true, true);
    listenBuffer.setSize (2, maxBlock, false, true, true);
    listenActive = -1;
    listenMix = 0.0f;
    auditionActive = -1;
    auditionMix = 0.0f;
    chainSilenced = false;
    inProbe.reset();
    outProbe.reset();
    sidechainProbe.reset();
    bypassMix = bypass->load() > 0.5f ? 1.0f : 0.0f;
    inputTrim.reset (sampleRate, kTrimRampSeconds);
    outputTrim.reset (sampleRate, kTrimRampSeconds);
    inputTrim.setCurrentAndTargetValue (gainFromDb (inputGain->load()));
    outputTrim.setCurrentAndTargetValue (gainFromDb (outputGain->load()));
    firstBlock = true;
    phaseReady.store (true);
    availableDelay.store (phase->latency());
    startTimer (8);
    applyPhaseLatency ((linearPhase->load() > 0.5f ? phase->latency() : 0) + saturationDelay(), true);
}

void RookEQProcessor::releaseResources()
{
    availableDelay.store (0);
    stopTimer();
}

void RookEQProcessor::reset()
{
    chain.reset();
    inputTrim.setCurrentAndTargetValue (gainFromDb (inputGain->load()));
    outputTrim.setCurrentAndTargetValue (gainFromDb (outputGain->load()));
    bypassMix = bypass->load() > 0.5f ? 1.0f : 0.0f;
    listenActive = -1;
    listenMix = 0.0f;
    firstBlock = true;
    phaseReady.store (true);
    auditionActive = -1;
    auditionMix = 0.0f;
    inProbe.reset();
    outProbe.reset();
    sidechainProbe.reset();
    chainSilenced = false;
}

bool RookEQProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    const auto sc = layouts.getChannelSet (true, 1);
    if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono()
        && sc != juce::AudioChannelSet::stereo())
        return false;

    return true;
}

double RookEQProcessor::getTailLengthSeconds() const
{
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    // Previous settings may still be audible during a crossfade.
    double transitionAllowance = decltype (chain)::toggleFadeSeconds;
    transitionAllowance += 2.0 * appliedDelay.load() / sr;
    if (saturationDelay() != 0) transitionAllowance += 0.5;
    struct Section { double b0, h1, h2; std::complex<double> p1, p2; };
    std::array<Section, numBands * BandDesign::maxSections> sections {};
    int count = 0, finiteSamples = 0;
    double radius = 0.0, legacyFloor = 0.0;
    for (int i = 0; i < numBands; ++i)
    {
        if (params[i].enabled->load() <= 0.5f)
            continue;
        Band b;
        b.shape = static_cast<Shape> (juce::jlimit (0, 7, int (params[i].shape->load())));
        b.frequencyHz = double (params[i].freq->load());
        b.gainDb = double (params[i].gain->load());
        b.q = double (params[i].q->load());
        b.slopeDbPerOct = double (params[i].slope->load());
        legacyFloor = std::max (legacyFloor, std::min (4.0, 6.9 * b.q
            / (juce::MathConstants<double>::pi * std::max (1.0, b.frequencyHz))));
        BandDesign design;
        design.build (b, sr);
        for (int k = 0; k < design.numSections; ++k)
        {
            const auto& s = design.sections[k];
            const double h1 = s.b1 - s.a1 * s.b0;
            const double h2 = s.b2 - s.a1 * h1 - s.a2 * s.b0;
            const auto disc = std::sqrt (std::complex<double> (s.a1 * s.a1 - 4.0 * s.a2, 0.0));
            const auto p1 = (-s.a1 + disc) * 0.5, p2 = (-s.a1 - disc) * 0.5;
            sections[size_t (count++)] = { s.b0, h1, h2, p1, p2 };
            if (h1 != 0.0 || h2 != 0.0)
            {
                finiteSamples += 2;
                radius = std::max ({ radius, std::abs (p1), std::abs (p2) });
            }
        }
    }
    if (radius >= 1.0)
        return std::numeric_limits<double>::infinity();
    if (radius == 0.0)
        return transitionAllowance + std::max (legacyFloor, finiteSamples / sr);
    double samples = std::numeric_limits<double>::infinity();
    for (double fraction : { 0.5, 0.75, 0.875, 0.9375 })
    {
        const double r = std::pow (radius, fraction);
        double logBound = std::log (20.0 / 1.0e-6);
        for (int k = 0; k < count; ++k)
        {
            const auto& s = sections[size_t (k)];
            double norm = std::abs (s.b0);
            if (s.h1 != 0.0 || s.h2 != 0.0)
            {
                const double gap = r - std::max (std::abs (s.p1), std::abs (s.p2));
                double residual = std::abs (s.h1) / gap
                    + std::min (std::abs (s.h2 - s.p1 * s.h1), std::abs (s.h2 - s.p2 * s.h1)) / (gap * gap);
                if (std::abs (s.p1 - s.p2) > 0.0)
                {
                    const auto c1 = (s.h2 - s.h1 * s.p2) / (s.p1 - s.p2);
                    const auto c2 = (s.h1 * s.p1 - s.h2) / (s.p1 - s.p2);
                    residual = std::min (residual, std::abs (c1) / (r - std::abs (s.p1))
                                                  + std::abs (c2) / (r - std::abs (s.p2)));
                }
                norm += residual;
            }
            logBound += std::log (std::max (1.0, norm));
        }
        samples = std::min (samples, std::ceil (logBound / -std::log (r)) + 2.0);
    }
    if (samples >= double (std::numeric_limits<int>::max()) - 1.0)
        return std::numeric_limits<double>::infinity();
    return transitionAllowance + std::max (legacyFloor, samples / sr);
}

void RookEQProcessor::pullParameters()
{
    for (int i = 0; i < numBands; ++i)
    {
        Band b;
        b.enabled       = params[i].enabled->load() > 0.5f;
        b.shape         = static_cast<Shape> (juce::jlimit (0, 7, int (params[i].shape->load())));
        b.frequencyHz   = double (params[i].freq->load());
        b.gainDb        = double (params[i].gain->load());
        b.q             = double (params[i].q->load());
        b.slopeDbPerOct = double (params[i].slope->load());
        b.placement     = static_cast<Placement> (juce::jlimit (0, 2, int (params[i].place->load())));
        b.dynOn          = params[i].dynOn->load() > 0.5f;
        b.dynThresholdDb = double (params[i].dynThreshold->load());
        b.dynAttackMs    = double (params[i].dynAttack->load());
        b.dynReleaseMs   = double (params[i].dynRelease->load());
        b.dynKneeDb      = double (params[i].dynKnee->load());
        b.dynExternalSidechain = params[i].dynExternal->load() > 0.5f;
        chain.setBand (i, b);
    }
}

void RookEQProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processAudio (buffer, bypass->load() > 0.5f);
}

void RookEQProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    processAudio (buffer, true);
}

void RookEQProcessor::processAudio (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    const int total = buffer.getNumSamples();

    diags.noteBlock (getSampleRate(), total, bypassed);
    if (! phase || total <= 0)
        return;
    const auto now = juce::Time::getMillisecondCounter();
    const bool resumed = now - lastAudioAt.exchange (now) >= phaseIdleMs;
    const bool previous = blockLinear;
    const int delay = appliedDelay.load();
    blockLinear = delay >= phase->latency();
    const bool active = delay == OutputSaturation::latency || delay == phase->latency() + OutputSaturation::latency;
    bool restart = firstBlock || (active != blockSaturation
                  && (resumed || startAtEndpoint.load() || phase->hasSilentHistory()));
    blockSaturation = active;
    if (firstBlock)
    {
        const int currentState = stateReloads.load();
        if (blockLinear || blockSaturation || preparedState != currentState)
        {
            preparedState = currentState;
            pullParameters();
            chain.prime();
            inputTrim.setCurrentAndTargetValue (gainFromDb (inputGain->load()));
            outputTrim.setCurrentAndTargetValue (gainFromDb (outputGain->load()));
            bypassMix = bypassed ? 1.0f : 0.0f;
        }
        phase->reset (blockLinear, (1 - bypassMix) * outputTrim.getCurrentValue());
        firstBlock = false;
    }
    else if ((resumed && ! phase->settled (blockLinear))
             || (blockLinear != previous && (startAtEndpoint.load() || (blockLinear && ! phase->ready()))))
    {
        phase->reset (blockLinear, (1 - bypassMix) * outputTrim.getCurrentValue());
        restart = true;
    }
    phase->setSaturation (int (saturationStyle->load()), saturationDrive->load(), active, restart);
    phase->setRunning (blockLinear || linearPhase->load() > 0.5f);

    if (preparedBlock > 0 && total > preparedBlock)
    {
        const int chans = buffer.getNumChannels();
        if (chans <= kMaxSplitChans)
        {
            float* ptrs[kMaxSplitChans];
            for (int off = 0; off < total; off += preparedBlock)
            {
                const int len = juce::jmin (preparedBlock, total - off);
                for (int ch = 0; ch < chans; ++ch)
                    ptrs[ch] = buffer.getWritePointer (ch) + off;

                juce::AudioBuffer<float> view (ptrs, chans, len);
                processChunk (view, bypassed);
            }
            return;
        }
    }

    processChunk (buffer, bypassed);
}

void RookEQProcessor::processChunk (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;

    const bool capApplies = preparedBlock > 0 && buffer.getNumChannels() <= kMaxSplitChans;
    diags.noteChunk (buffer.getNumSamples(), capApplies ? preparedBlock : 0);
    jassert (! capApplies || buffer.getNumSamples() <= preparedBlock);

    const int numIn = getBusBuffer (buffer, true, 0).getNumChannels();
    const int numOut = getTotalNumOutputChannels();
    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const int n = buffer.getNumSamples();
    // Fade out monitoring before bypass to avoid overlapping gain dips.
    const float bypassTarget = (bypassed && (listenMix > 0.0f || auditionMix > 0.0f)) ? bypassMix
                             : bypassed ? 1.0f : 0.0f;

    const int chans = juce::jmin (numIn, 2);
    auto scBuffer = getBusBuffer (buffer, true, 1);
    const int scChans = juce::jmin (scBuffer.getNumChannels(), 2);
    sidechainSpecAvailable.store (scChans > 0, std::memory_order_relaxed);
    if (scChans > 0)
    {
        sidechainSpecTap.push (scBuffer.getArrayOfReadPointers(), scChans, n);
        sidechainProbe.push (scBuffer.getArrayOfReadPointers(), scChans, n);
    }
    else
    {
        sidechainProbe.reset();
    }

    const bool canMix = dryBuffer.getNumSamples() >= n;
    if (! canMix || chans < 1)
        return;
    int invalid = 0;
    for (int ch = 0; ch < chans; ++ch)
    {
        auto* samples = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (samples[i]))
            {
                samples[i] = 0;
                ++invalid;
            }
    }
    diags.noteNonFinite (invalid);

    if (canMix)
        for (int ch = 0; ch < chans; ++ch)
            juce::FloatVectorOperations::copy (dryBuffer.getWritePointer (ch),
                                               buffer.getReadPointer (ch), n);

    if (bypassed && bypassMix >= 1.0f && ! blockLinear && phase->settled (false)
        && linearPhase->load() <= 0.5f && ! phase->saturationRunning())
    {
        bypassMix = 1.0f;
        // Clear the frozen filter tail before the chain resumes.
        if (! chainSilenced)
        {
            chain.reset();
            phase->reset (false, 0);
            phaseReady.store (false);
            chainSilenced = true;
        }
        listenActive = -1;
        auditionActive = -1;
        auditionMix = 0.0f;
        inProbe.push (buffer.getArrayOfReadPointers(), chans, n);
        preSpecTap.push (buffer.getArrayOfReadPointers(), chans, n);
        if (canMix)
            for (int ch = 0; ch < chans; ++ch)
                buffer.copyFrom (ch, 0, dryBuffer, ch, 0, n);
        outProbe.push (buffer.getArrayOfReadPointers(), chans, n);
        postSpecTap.push (buffer.getArrayOfReadPointers(), chans, n);
        return;
    }

    chainSilenced = false;

    const bool needsMix = canMix && ((bypassMix != bypassTarget) || bypassMix > 0.0f);

    auto mainBuffer = getBusBuffer (buffer, true, 0);
    inputTrim.setTargetValue (gainFromDb (inputGain->load()));
    inputTrim.applyGain (mainBuffer, n);

    inProbe.push (buffer.getArrayOfReadPointers(), chans, n);
    preSpecTap.push (buffer.getArrayOfReadPointers(), chans, n);

    pullParameters();
    // Keep the current detector and listen sources until their fades reach zero.
    const int requestedAudition = auditionBand.load (std::memory_order_relaxed);
    const int wantAudition = chain.canAudition (requestedAudition) ? requestedAudition : -1;
    const bool canAudition = auditionBuffer.getNumSamples() >= n;
    if (auditionMix <= 0.0f)
    {
        auditionActive = wantAudition;
        chain.clearAuditionSource();
    }
    const int runAudition = canAudition ? auditionActive : -1;
    const int wantListen = listenBand.load (std::memory_order_relaxed);
    const bool canListen = listenBuffer.getNumSamples() >= n;
    if (wantListen != listenActive && listenMix <= 0.0f)
        listenActive = wantListen;
    const int runListen = canListen ? listenActive : -1;
    const auto observe = [this, chans] (int offset, int size, const auto& raw, auto wet,
                                               const auto& active, const auto& next, int remaining, int duration)
    {
        phase->observe (offset, size, raw, wet, chans, active, next, remaining, duration);
    };
    chain.process (buffer.getArrayOfWritePointers(), chans, n,
                   scBuffer.getNumChannels() > 0 ? scBuffer.getArrayOfWritePointers() : nullptr,
                   scBuffer.getNumChannels(),
                   runAudition,
                   runAudition >= 0 ? auditionBuffer.getArrayOfWritePointers() : nullptr,
                   runAudition >= 0 ? auditionBuffer.getNumSamples() : 0,
                   runListen,
                   runListen >= 0 ? listenBuffer.getArrayOfWritePointers() : nullptr,
                   runListen >= 0 ? listenBuffer.getNumSamples() : 0, observe);

    phase->captureWet (buffer.getArrayOfWritePointers(), chans, n);
    outputTrim.setTargetValue (gainFromDb (outputGain->load()));
    if (outputTrim.isSmoothing())
    {
        for (int i = 0; i < n; ++i)
        {
            const float gain = outputTrim.getNextValue();
            phase->setGain (i, gain);
            for (int ch = 0; ch < chans; ++ch)
            {
                buffer.getWritePointer (ch)[i] *= gain;
                if (runListen >= 0) listenBuffer.getWritePointer (ch)[i] *= gain;
            }
        }
    }
    else
    {
        const float gain = outputTrim.getCurrentValue();
        for (int i = 0; i < n; ++i)
            phase->setGain (i, gain);
        mainBuffer.applyGain (gain);
        if (runListen >= 0) listenBuffer.applyGain (0, n, gain);
    }

    const auto crossfade = [this, &buffer, chans, n] (const juce::AudioBuffer<float>& source,
                                                       float start, float target)
    {
        const float step = float (1.0 / juce::jmax (1.0, 0.015 * getSampleRate()));
        float mix = start;
        for (int ch = 0; ch < chans; ++ch)
        {
            mix = start;
            float* out = buffer.getWritePointer (ch);
            const float* in = source.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
            {
                if (mix < target)      mix = juce::jmin (target, mix + step);
                else if (mix > target) mix = juce::jmax (target, mix - step);
                if (ch == 0)
                    phase->fadeWet (i, 1.0f - mix);
                out[i] = out[i] * (1.0f - mix) + in[i] * mix;
            }
        }
        return mix;
    };

    if (needsMix)
        bypassMix = crossfade (dryBuffer, bypassMix, bypassTarget);
    else if (! canMix)
        bypassMix = bypassTarget;

    if (runAudition >= 0)
    {
        const float target = wantAudition == auditionActive && chain.auditionSourceIsCurrent (auditionActive)
                             && ! bypassed ? 1.0f : 0.0f;
        if (auditionMix > 0.0f || target > 0.0f)
            auditionMix = crossfade (auditionBuffer, auditionMix, target);
        if (auditionMix <= 0.0f && target <= 0.0f)
            auditionActive = -1;
    }
    else
    {
        auditionActive = -1;
        auditionMix = 0.0f;
    }

    if (runListen >= 0)
    {
        const float target = (wantListen == listenActive && chain.listenIsLive() && ! bypassed)
                           ? 1.0f : 0.0f;
        listenMix = crossfade (listenBuffer, listenMix, target);
        if (listenMix <= 0.0f && target <= 0.0f)
            listenActive = -1;
    }
    else if (listenActive < 0)
    {
        listenMix = 0.0f;
    }

    phase->finish (buffer.getArrayOfWritePointers(), chans, n, blockLinear);
    phaseReady.store (phase->ready());
    postSpecTap.push (buffer.getArrayOfReadPointers(), chans, n);

    int bad = 0;
    float pk = 0.0f;
    for (int ch = 0; ch < juce::jmin (numIn, 2); ++ch)
    {
        float* d = buffer.getWritePointer (ch);
        float chPk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            if (! std::isfinite (d[i])) { ++bad; d[i] = 0.0f; }
            else chPk = juce::jmax (chPk, std::abs (d[i]));
        }
        outProbe.bump (ch, chPk);
        pk = juce::jmax (pk, chPk);
    }
    diags.noteNonFinite (bad);
    diags.notePeak (pk);
}

juce::AudioProcessorEditor* RookEQProcessor::createEditor()
{
    return new RookEQEditor (*this);
}

void RookEQProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    captureActiveComparisonState();
    auto tree = apvts.copyState();
    tree.setProperty ("editorWidth",  editorWidth.load(),  nullptr);
    tree.setProperty ("editorHeight", editorHeight.load(), nullptr);
    tree.setProperty ("editorView",   editorView.load(),   nullptr);
    tree.setProperty ("editorManualRange", editorRangeStep.load(), nullptr);
    tree.setProperty ("editorScalePercent", editorScalePercent.load(), nullptr);
    tree.setProperty ("themeId", themeId.load(), nullptr);
    // Older sessions used the same indices for different themes.
    tree.setProperty ("themeName", rookeq::themeName (themeId.load()), nullptr);
    tree.setProperty ("analyzerOn",     analyzerOn.load(),     nullptr);
    tree.setProperty ("analyzerBlock",  analyzerBlock.load(),  nullptr);
    tree.setProperty ("analyzerSmooth", analyzerSmooth.load(), nullptr);
    tree.setProperty ("analyzerSpeed",  analyzerSpeed.load(),  nullptr);
    tree.setProperty ("analyzerHold",   analyzerHold.load(),   nullptr);
    tree.setProperty ("analyzerHoldTime", analyzerHoldTime.load(), nullptr);
    tree.setProperty ("analyzerSource", analyzerSource.load(), nullptr);
    tree.setProperty ("presetName", presetName(), nullptr);
    tree.setProperty ("presetReferenceVersion", 2, nullptr);
    if (presetReferenceValid.load (std::memory_order_relaxed))
        tree.setProperty ("presetReference", juce::String::toHexString (
            static_cast<juce::int64> (presetReferenceFingerprint.load (std::memory_order_relaxed))), nullptr);
    juce::ValueTree comparisonTree (kComparisonType);
    comparisonTree.setProperty ("active", comparisonSlotValue.load(), nullptr);
    {
        const juce::ScopedLock sl (comparisonStore->lock);
        for (int i = 0; i < 2; ++i)
        {
            juce::ValueTree slotTree (i == 0 ? kComparisonAType : kComparisonBType);
            slotTree.addChild (comparisonStore->states[size_t (i)].createCopy(), -1, nullptr);
            comparisonTree.addChild (slotTree, -1, nullptr);
        }
    }
    tree.addChild (comparisonTree, -1, nullptr);
    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void RookEQProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto text = stateTextWithinLimits (data, sizeInBytes);
    if (text.isEmpty() || ! nestingIsSane (text))
        return;

    if (auto xml = juce::parseXML (text))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            removeNonFiniteParameterValues (tree);

            std::array<juce::ValueTree, 2> recalledComparisons;
            auto comparisonTree = tree.getChildWithName (kComparisonType);
            bool comparisonValid = comparisonTree.isValid();
            if (comparisonValid)
            {
                const juce::Identifier slotTypes[] { kComparisonAType, kComparisonBType };
                for (int i = 0; i < 2; ++i)
                {
                    const auto slotTree = comparisonTree.getChildWithName (slotTypes[i]);
                    recalledComparisons[size_t (i)] = slotTree.getChildWithName (apvts.state.getType());
                    comparisonValid = comparisonValid
                        && recalledComparisons[size_t (i)].isValid();
                }
                tree.removeChild (comparisonTree, nullptr);
            }

            const auto includeOutputControls = [] (juce::ValueTree sound)
            {
                for (auto id : { "linearPhase", "saturationStyle", "saturationDrive" })
                    if (sound.isValid() && ! sound.getChildWithProperty ("id", id).isValid())
                        sound.appendChild (juce::ValueTree ("PARAM", { { "id", id }, { "value", 0.0f } }), nullptr);
            };
            includeOutputControls (tree);
            if (comparisonValid)
                for (auto& slot : recalledComparisons)
                    includeOutputControls (slot);

            editorWidth  = int (tree.getProperty ("editorWidth",  Defaults::editorWidth));
            editorHeight = int (tree.getProperty ("editorHeight", Defaults::editorHeight));
            editorView   = juce::jlimit (0, 2,
                               int (tree.getProperty ("editorView", Defaults::editorView)));
            editorRangeStep = int (tree.getProperty ("editorManualRange", Defaults::editorRangeStep));
            editorScalePercent = juce::jlimit (75, 200,
                int (tree.getProperty ("editorScalePercent", Defaults::editorScalePercent)));
            themeId = rookeq::themeIdForName (
                tree.getProperty ("themeName", juce::String()).toString());
            analyzerOn     = int (tree.getProperty ("analyzerOn",     Defaults::analyzerOn));
            analyzerBlock  = int (tree.getProperty ("analyzerBlock",  Defaults::analyzerBlock));
            analyzerSmooth = int (tree.getProperty ("analyzerSmooth", Defaults::analyzerSmooth));
            analyzerSpeed  = int (tree.getProperty ("analyzerSpeed",  Defaults::analyzerSpeed));
            analyzerHold   = int (tree.getProperty ("analyzerHold",   Defaults::analyzerHold));
            analyzerHoldTime = int (tree.getProperty ("analyzerHoldTime", Defaults::analyzerHoldTime));
            analyzerSource = juce::jlimit (0, int (AnalyzerSource::count) - 1,
                int (tree.getProperty ("analyzerSource", Defaults::analyzerSource)));
            setPresetName (tree.getProperty ("presetName", juce::String()).toString().substring (0, 128));
            apvts.replaceState (tree);
            const auto currentFingerprint = soundStateFingerprint();
            const auto referenceText = tree.getProperty ("presetReference", juce::String()).toString();
            const bool hasReference = referenceText.isNotEmpty();
            auto referenceFingerprint = hasReference
                ? static_cast<uint64_t> (referenceText.getHexValue64())
                : currentFingerprint;
            if (! tree.hasProperty ("presetReferenceVersion") && referenceFingerprint != currentFingerprint
                && referenceFingerprint == soundStateFingerprint (true))
                referenceFingerprint = currentFingerprint;
            presetReferenceFingerprint.store (referenceFingerprint, std::memory_order_relaxed);
            presetReferenceValid.store (true, std::memory_order_relaxed);
            presetModifiedValue.store (currentFingerprint != referenceFingerprint,
                                       std::memory_order_relaxed);
            presetStateChanged.store (false, std::memory_order_relaxed);
            if (comparisonValid)
            {
                const juce::ScopedLock sl (comparisonStore->lock);
                for (int i = 0; i < 2; ++i)
                {
                    comparisonStore->states[size_t (i)] = recalledComparisons[size_t (i)].createCopy();
                    comparisonStore->states[size_t (i)].removeAllProperties (nullptr);
                }
                comparisonSlotValue.store (
                    juce::jlimit (0, 1, int (comparisonTree.getProperty ("active", 0))),
                    std::memory_order_relaxed);
            }
            else
            {
                auto recalledSound = soundState();
                const juce::ScopedLock sl (comparisonStore->lock);
                comparisonStore->states[0] = recalledSound;
                comparisonStore->states[1] = recalledSound.createCopy();
                comparisonSlotValue.store (int (ComparisonSlot::a), std::memory_order_relaxed);
            }
            ++stateReloads;
            if (! restoringUndoState && undoCaptureDepth == 0)
                undoHistory.clearUndoHistory();
            if (auto* manager = juce::MessageManager::getInstanceWithoutCreating();
                ! restoringUndoState && manager != nullptr && manager->isThisTheMessageThread())
                if (const int delay = availableDelay.load())
                    applyPhaseLatency ((linearPhase->load() > 0.5f ? delay : 0) + saturationDelay(), true);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RookEQProcessor();
}
