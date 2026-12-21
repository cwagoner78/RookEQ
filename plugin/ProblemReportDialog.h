#pragma once

#include "ProblemReporter.h"
#include "RookEQLookAndFeel.h"

struct RookEQEditorTestAccess;

namespace rookeq
{
class ProblemReportDialog final : public juce::AlertWindow, private juce::Timer
{
public:
    ProblemReportDialog (ProblemReporter&, const Theme&, juce::Component*);
    ~ProblemReportDialog() override;
private:
    friend struct ::RookEQEditorTestAccess;
    struct Content final : juce::Component
    {
        Content();
        void resized() override;
        juce::ComboBox drafts;
        juce::Label prompt, attachment, status;
        juce::TextEditor description;
        juce::TextButton attach { "Attach PNG..." }, remove { "Remove" }, send { "Send report" }, save { "Save ZIP..." };
    } content;
    void timerCallback() override;
    void selectDraft();
    void submit (const juce::File& destination = {});
    void chooseScreenshot();
    void chooseDestination();
    RookEQLookAndFeel style;
    ProblemReporter& reporter;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File screenshot;
    juce::String selectedId;
    std::vector<ProblemReporter::Draft> drafts;
    int revision = -1;
    bool completed = false;
};
}
