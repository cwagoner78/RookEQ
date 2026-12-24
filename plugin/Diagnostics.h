#pragma once

#include <atomic>
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/FilterDesign.h"

namespace rookeq
{
class Diagnostics
{
public:
    void noteBlock (double sampleRate, int numSamples, bool bypassed) noexcept
    {
        sr.store (sampleRate, std::memory_order_relaxed);
        blocks.fetch_add (1, std::memory_order_relaxed);
        const int lo = minBlock.load (std::memory_order_relaxed);
        const int hi = maxBlock.load (std::memory_order_relaxed);
        if (numSamples < lo || lo == 0) minBlock.store (numSamples, std::memory_order_relaxed);
        if (numSamples > hi)            maxBlock.store (numSamples, std::memory_order_relaxed);
        if (bypassed) bypassBlocks.fetch_add (1, std::memory_order_relaxed);
    }

    void noteChunk (int numSamples, int cap) noexcept
    {
        if (numSamples > maxChunk.load (std::memory_order_relaxed))
            maxChunk.store (numSamples, std::memory_order_relaxed);
        if (cap > 0 && numSamples > cap)
            chunkOverruns.fetch_add (1, std::memory_order_relaxed);
        chunkCap.store (cap, std::memory_order_relaxed);
    }

    void noteNonFinite (int count) noexcept
    {
        if (count > 0) nonFinite.fetch_add (count, std::memory_order_relaxed);
    }

    void notePeak (float p) noexcept
    {
        float cur = peak.load (std::memory_order_relaxed);
        while (p > cur && ! peak.compare_exchange_weak (cur, p, std::memory_order_relaxed)) {}
    }

    Diagnostics();
    ~Diagnostics();
    using Parameters = std::vector<std::pair<juce::String, std::atomic<float>*>>;
    using ExportCallback = std::function<void (juce::Result)>;
    void start (Parameters, const juce::File& directory = logDirectory(), int intervalMs = 5000);
    void stop();
    void writeSnapshot (const juce::String& note, const juce::String& paramDump);
    bool exportReport (const juce::File&, ExportCallback);
    juce::String snapshot (const juce::String&, const juce::String&) const;
    juce::String summary() const;
    juce::String reportSummary() const;
    juce::File logFile() const;
    const juce::String& instanceId() const { return instance; }
    static juce::String sessionId();
    static juce::String sessionHeader();
    static constexpr const char* dataFolder() noexcept
    {
       #if ROOKEQ_PREVIEW
        return JucePlugin_Name;
       #else
        return "Rook EQ";
       #endif
    }
    static juce::File logDirectory();
    static juce::String redact (const juce::String&);
    static juce::Array<juce::File> logFiles (const juce::File&);
    static bool pruneOldSessions (const juce::File&);
    struct ProblemDetails
    {
        juce::String id, description;
        juce::MemoryBlock screenshot;
        juce::String sourceInstance;
    };
    static juce::Result createReport (const juce::File& directory, const juce::File& destination,
                                      const juce::String& summary, const ProblemDetails* = nullptr);
    static constexpr int maxFiles = 40;
    static constexpr juce::int64 maxFileBytes = 512 * 1024;
    static constexpr int retentionDays = 7;
    static std::atomic<bool>& runtimeEnable();

    long long blockCount()    const noexcept { return blocks.load (std::memory_order_relaxed); }
    long long bypassedCount() const noexcept { return bypassBlocks.load (std::memory_order_relaxed); }
    double    sampleRate()    const noexcept { return sr.load (std::memory_order_relaxed); }
    int       smallestBlock() const noexcept { return minBlock.load (std::memory_order_relaxed); }
    int       largestBlock()  const noexcept { return maxBlock.load (std::memory_order_relaxed); }
    int       largestChunk()  const noexcept { return maxChunk.load (std::memory_order_relaxed); }
    long long chunkOverrunCount() const noexcept { return chunkOverruns.load (std::memory_order_relaxed); }
    int       chunkCapSeen()      const noexcept { return chunkCap.load (std::memory_order_relaxed); }

private:
    struct Worker;
    std::unique_ptr<Worker> worker;
    const juce::String instance { juce::Uuid().toString() };
    std::atomic<double> sr { 0.0 };
    std::atomic<long long> blocks { 0 };
    std::atomic<long long> bypassBlocks { 0 };
    std::atomic<long long> nonFinite { 0 };
    std::atomic<int> minBlock { 0 };
    std::atomic<int> maxBlock { 0 };
    std::atomic<int> maxChunk { 0 };
    std::atomic<long long> chunkOverruns { 0 };
    std::atomic<int> chunkCap { 0 };
    std::atomic<float> peak { 0.0f };
};

#if ROOKEQ_ENABLE_LOGGING
 #define ROOKEQ_LOG(diag, note, dump) (diag).writeSnapshot (note, dump)
#else
bool rookeqLogArgsAreWellFormed (const juce::String& note, const juce::String& paramDump);
 #define ROOKEQ_LOG(diag, note, dump) \
    ((void) sizeof (::rookeq::rookeqLogArgsAreWellFormed (note, dump)))
#endif
}
