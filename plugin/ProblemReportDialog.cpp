#include "ProblemReportDialog.h"
#include "RookEQFonts.h"

namespace rookeq
{
ProblemReportDialog::Content::Content()
{
    for (juce::Component* c : std::initializer_list<juce::Component*> {
            &drafts, &prompt, &description, &attachment, &attach, &remove, &status, &send, &save })
        addAndMakeVisible (c);
    drafts.setTextWhenNothingSelected ("New report");
    drafts.setTitle ("New or saved report");
    prompt.setText ("What happened, what did you expect, and how can we reproduce it?", juce::dontSendNotification);
    description.setMultiLine (true, true);
    description.setReturnKeyStartsNewLine (true);
    description.setInputRestrictions (4000);
    description.setFont (bodyFont (15.0f));
    description.setTitle ("Problem description");
    description.setTextToShowWhenEmpty ("Describe the problem (up to 4000 characters).", juce::Colours::grey);
    for (auto* label : { &prompt, &attachment, &status })
    {
        label->setFont (bodyFont (14.0f));
        label->setJustificationType (juce::Justification::topLeft);
    }
    attachment.setText ("No screenshot attached", juce::dontSendNotification);
    setSize (520, 340);
}

void ProblemReportDialog::Content::resized()
{
    drafts.setBounds (0, 0, getWidth(), 28);
    prompt.setBounds (0, 38, getWidth(), 23);
    description.setBounds (0, 64, getWidth(), 120);
    attach.setBounds (0, 195, 135, 28);
    remove.setBounds (143, 195, 80, 28);
    attachment.setBounds (231, 199, getWidth() - 231, 26);
    status.setBounds (0, 236, getWidth(), 62);
    save.setBounds (getWidth() - 258, 308, 120, 30);
    send.setBounds (getWidth() - 130, 308, 130, 30);
}

ProblemReportDialog::ProblemReportDialog (ProblemReporter& r, const Theme& theme, juce::Component* associated)
    : AlertWindow ("Report a problem",
        "Send a private report with diagnostics from this and the previous session, build and host information, audio settings and your description.\n"
        "Nothing uploads until you send or retry. Check your text and screenshot for private information. Screenshots are resized; no audio or projects are collected.",
        juce::MessageBoxIconType::NoIcon, associated), reporter (r)
{
    style.setTheme (theme);
    setLookAndFeel (&style);
    for (auto* label : { &content.prompt, &content.attachment, &content.status })
        label->setColour (juce::Label::textColourId, theme.text);
    content.description.setTextToShowWhenEmpty ("Describe the problem (up to 4000 characters).", theme.textDim);
    addCustomComponent (&content);
    addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    content.send.onClick = [this] { submit(); };
    content.save.onClick = [this] { chooseDestination(); };
    content.attach.onClick = [this] { chooseScreenshot(); };
    content.remove.onClick = [this]
    {
        screenshot = {};
        content.attachment.setText ("No screenshot attached", juce::dontSendNotification);
        content.remove.setEnabled (false);
    };
    content.drafts.onChange = [this] { selectDraft(); };
    content.description.onTextChange = [this]
    {
        if (selectedId.isEmpty() && ! reporter.state().busy)
            content.status.setText ({}, juce::dontSendNotification);
    };
    timerCallback();
    startTimerHz (10);
}

ProblemReportDialog::~ProblemReportDialog()
{
    stopTimer();
    chooser.reset();
    removeCustomComponent (0);
    setLookAndFeel (nullptr);
}

void ProblemReportDialog::selectDraft()
{
    completed = false;
    const int index = content.drafts.getSelectedId() - 2;
    selectedId = index >= 0 && index < (int) drafts.size() ? drafts[size_t (index)].id : juce::String();
    content.description.setText (selectedId.isEmpty() ? juce::String() : drafts[size_t (index)].description, false);
    screenshot = {};
    content.attachment.setText (selectedId.isEmpty() ? "No screenshot attached" : "Saved report contents retained", juce::dontSendNotification);
    content.status.setText (selectedId.isEmpty() ? "" : "Retry sends the same saved report, including its original diagnostics and screenshot.", juce::dontSendNotification);
    content.description.setReadOnly (selectedId.isNotEmpty());
    content.attach.setEnabled (selectedId.isEmpty());
    content.remove.setEnabled (false);
    content.send.setButtonText (selectedId.isEmpty() ? "Send report" : "Retry report");
    content.send.setEnabled (true);
}

void ProblemReportDialog::timerCallback()
{
    const auto state = reporter.state();
    if (revision == state.revision) return;
    revision = state.revision;
    drafts = state.drafts;
    if (! state.busy && state.id.isNotEmpty())
    {
        selectedId = state.id;
        for (const auto& draft : drafts)
            if (draft.id == selectedId) content.description.setText (draft.description, false);
        content.attachment.setText ("Saved report contents retained", juce::dontSendNotification);
    }
    if (state.reference.isNotEmpty()) selectedId.clear();
    content.drafts.clear (juce::dontSendNotification);
    content.drafts.addItem ("New report", 1);
    int selection = 1;
    for (int i = 0; i < (int) drafts.size(); ++i)
    {
        content.drafts.addItem ("Saved " + drafts[size_t (i)].id.substring (0, 8) + ": "
            + drafts[size_t (i)].description.replaceCharacters ("\r\n", "  ").substring (0, 36), i + 2);
        if (drafts[size_t (i)].id == selectedId) selection = i + 2;
    }
    content.drafts.setSelectedId (selection, juce::dontSendNotification);
    content.drafts.setEnabled (! state.busy);
    content.description.setReadOnly (state.busy || selectedId.isNotEmpty());
    content.attach.setEnabled (! state.busy && selectedId.isEmpty());
    content.remove.setEnabled (! state.busy && selectedId.isEmpty() && screenshot != juce::File());
    completed = state.reference.isNotEmpty();
    content.send.setEnabled (! state.busy);
    content.save.setEnabled (! state.busy);
    content.send.setButtonText (completed ? "New report" : (selectedId.isEmpty() ? "Send report" : "Retry report"));
    content.status.setText (state.message, juce::dontSendNotification);
}

void ProblemReportDialog::submit (const juce::File& destination)
{
    if (reporter.state().busy || chooser != nullptr) return;
    if (completed && destination == juce::File())
    {
        content.drafts.setSelectedId (1, juce::dontSendNotification);
        selectDraft();
        return;
    }
    if (selectedId.isEmpty() && content.description.getText().trim().isEmpty())
    {
        content.status.setText ("Describe the problem before sending or saving it.", juce::dontSendNotification);
        content.description.grabKeyboardFocus();
        return;
    }
    const bool started = selectedId.isEmpty() ? reporter.create (content.description.getText(), screenshot, destination)
        : (destination == juce::File() ? reporter.retry (selectedId) : reporter.exportDraft (selectedId, destination));
    if (! started) content.status.setText ("Another report is being prepared. Please retry.", juce::dontSendNotification);
    else timerCallback();
}

void ProblemReportDialog::chooseScreenshot()
{
    if (chooser != nullptr) return;
    chooser = std::make_unique<juce::FileChooser> ("Attach a PNG screenshot (up to 5 MB)", juce::File(), "*.png", true, false, this);
    juce::Component::SafePointer<ProblemReportDialog> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto file = fc.getResult();
            safe->chooser.reset();
            if (file == juce::File()) return;
            safe->screenshot = file;
            safe->content.attachment.setText (file.getFileName(), juce::dontSendNotification);
            safe->content.remove.setEnabled (true);
        });
}

void ProblemReportDialog::chooseDestination()
{
    if (chooser != nullptr) return;
    chooser = std::make_unique<juce::FileChooser> ("Save report ZIP",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("RookEQ-problem.zip"), "*.zip", true, false, this);
    juce::Component::SafePointer<ProblemReportDialog> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto file = fc.getResult();
            safe->chooser.reset();
            if (file != juce::File()) safe->submit (file.withFileExtension (".zip"));
        });
}
}
