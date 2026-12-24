#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace rookeq
{
class UpdateChecker final : private juce::Thread
{
public:
    using Fetch = std::function<juce::String()>;

    UpdateChecker();
    explicit UpdateChecker (juce::File preferences, Fetch = {});
    ~UpdateChecker() override;

    bool weekly() const;
    bool setWeekly (bool enabled);
    void checkNow();
    void poll (juce::int64 now);
    bool busy() const { return pending; }
    bool failed() const { return lastCheckFailed; }
    const juce::String& available() const { return newer; }

    static juce::String stableVersion (const juce::String& response);
    static bool isNewer (const juce::String& release, const juce::String& installed);
    static juce::URL releasePage();

private:
    void run() override;
    bool claimCheck (bool automatic, juce::int64 now);
    void start (bool automatic, juce::int64 now);
    void display (const juce::String& version);

    const juce::File file;
    const Fetch fetch;
    juce::String result, newer;
    juce::int64 nextPoll = 0, claimed = 0;
    bool pending = false, background = false, lastCheckFailed = false;
};
}
