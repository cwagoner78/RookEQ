#pragma once

#include "Diagnostics.h"

struct RookEQProblemReporterTestAccess;

namespace rookeq
{
class ProblemReporter final : private juce::Thread
{
public:
    struct Draft { juce::String id, description; };
    struct State
    {
        bool busy = false;
        juce::String message, id, reference;
        std::vector<Draft> drafts;
        int revision = 0;
    };
    struct Reply { int status = 0; juce::String body; };
    using Transport = std::function<Reply (const juce::String&, const std::atomic<bool>&)>;

    explicit ProblemReporter (Diagnostics&, juce::File directory = outboxDirectory(), Transport = {});
    ~ProblemReporter() override;
    State state() const;
    bool create (const juce::String& description, const juce::File& screenshot,
                 const juce::File& exportDestination = {});
    bool retry (const juce::String& id);
    bool exportDraft (const juce::String& id, const juce::File& destination);
    static juce::File outboxDirectory();
    static bool endpointConfigured();
    static bool validId (const juce::String&);
    static constexpr int maxArchiveBytes = 2 * 1024 * 1024;
    static constexpr int maxRequestBytes = 3 * 1024 * 1024;
    static constexpr int maxDrafts = 10;

private:
    friend struct ::RookEQProblemReporterTestAccess;
    struct Task { juce::String id, description; juce::File screenshot, destination; bool fresh = false; };
    bool enqueue (Task);
    void run() override;
    void execute (const Task&);
    void refreshDrafts();
    void finish (const juce::String& message, const juce::String& id = {}, const juce::String& reference = {});
    Reply post (const juce::String&);
    static juce::String readResponse (juce::InputStream&, const std::atomic<bool>&);
    Diagnostics& diagnostics;
    const juce::File directory;
    Transport transport;
    mutable juce::CriticalSection mutex;
    State current;
    Task pending;
    bool hasTask = false;
    std::atomic<bool> cancelled { false };
    std::shared_ptr<juce::WebInputStream> connection;
};
}
