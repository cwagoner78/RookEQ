#include "plugin/PluginProcessor.h"
#include <string>
#include <thread>

struct RookEQProblemReporterTestAccess
{
    static juce::String response (juce::InputStream& stream, const std::atomic<bool>& cancelled)
    { return rookeq::ProblemReporter::readResponse (stream, cancelled); }
};

void diagnosticsChecks (int& checks, int& failures)
{
    using D = rookeq::Diagnostics;
    auto expect = [&] (bool ok, const char* message)
    {
        ++checks;
        if (! ok) { ++failures; std::printf ("FAIL: diagnostics %s\n", message); }
    };
    const auto working = juce::File::getCurrentWorkingDirectory();
    const auto root = working.getChildFile ("rookeq-diagnostics-" + juce::Uuid().toString());
    if (root.createDirectory().failed())
    {
        expect (false, "cannot create the diagnostics test directory");
        return;
    }
    const auto logs = root.getChildFile ("logs");
    logs.createDirectory();
    const auto header = D::sessionHeader();
    expect (header.contains ("host=") && header.contains ("os=") && header.contains ("format=")
            && header.contains ("arch=") && header.contains ("build="), "header identifies host, OS, format, architecture and build");
    const auto identity = header.fromFirstOccurrenceOf ("build=", false, false).upToFirstOccurrenceOf (" ", false, false);
    expect (identity.length() == 64 && identity.containsOnly ("0123456789abcdef"), "build fingerprint is SHA256");
    expect (D::logDirectory().isAChildOf (working), "headless logs stay inside the test directory");
    expect (D::redact ("event\nX:\\Fixture\\private\\Project One\n/home/private/session\n\\\\server\\private\na=1")
            == "event\n[path-bearing line excluded]\n[path-bearing line excluded]\n[path-bearing line excluded]\na=1", "path-bearing lines are excluded");
    auto name = [] (int i) { return "rookeq-v2-" + juce::String::repeatedString ("a", 32) + "-"
        + juce::String::toHexString (i).paddedLeft ('0', 32) + ".log"; };
    for (int i = 0; i < 45; ++i)
    {
        const auto file = logs.getChildFile (name (i));
        file.replaceWithText ("fixture\n");
        file.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::seconds (45 - i));
    }
    logs.getChildFile ("unrelated.txt").replaceWithText ("private");
    logs.getChildFile ("rookeq-session-legacy.log").replaceWithText ("private");
    logs.getChildFile ("rookeq-v2-personal.log").replaceWithText ("private");
    expect (D::pruneOldSessions (logs) && D::logFiles (logs).size() == D::maxFiles, "retention limits global file count");
    expect (! logs.getChildFile (name (0)).exists() && logs.getChildFile (name (44)).exists(), "retention removes oldest files first");
    logs.getChildFile (name (44)).setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (8));
    expect (D::pruneOldSessions (logs) && ! logs.getChildFile (name (44)).exists(), "retention removes expired files");
    logs.getChildFile (name (43)).replaceWithText (juce::String::repeatedString ("x", int (D::maxFileBytes + 1)));
    expect (D::pruneOldSessions (logs) && ! logs.getChildFile (name (43)).exists(), "oversized logs cannot defeat the disk bound");
    expect (logs.getChildFile ("unrelated.txt").exists() && logs.getChildFile ("rookeq-session-legacy.log").exists()
            && logs.getChildFile ("rookeq-v2-personal.log").exists(), "retention preserves unrelated and legacy files");
    logs.getChildFile (name (42)).replaceWithText ("event=retained\nX:/Fixture/private/Project One\n");
    const auto report = root.getChildFile ("report.zip");
    expect (D::createReport (logs, report, header + "\n/private/location").wasOk(), "offline ZIP export succeeds");
    juce::ZipFile zip (report);
    bool privateData = false, summary = false, event = false;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* entry = zip.getEntry (i);
        std::unique_ptr<juce::InputStream> stream (zip.createStreamForEntry (i));
        const auto text = stream != nullptr ? stream->readEntireStreamAsString() : "private";
        privateData = privateData || text.contains ("private") || entry->filename.contains ("legacy")
            || entry->filename.contains ("personal") || entry->filename.contains ("unrelated");
        summary = summary || (entry->filename == "summary.txt" && text.contains (identity));
        event = event || text.contains ("event=retained");
    }
    expect (! privateData && summary && event && zip.getNumEntries() == D::logFiles (logs).size() + 1,
            "ZIP contains summary and owned recent logs with redaction");
    const auto originalSize = report.getSize();
    expect (D::createReport (logs, report, "replacement").failed() && report.getSize() == originalSize, "existing exports are preserved");
    expect (D::createReport (logs, logs.getChildFile ("inside.zip"), header).failed(), "exports cannot enter the collection directory");
    expect (D::createReport (logs, root.getChildFile ("missing/report.zip"), header).failed(), "unwritable destination fails explicitly");
    expect (D::createReport (root.getChildFile ("absent"), root.getChildFile ("absent.zip"), header).failed(), "missing logs fail explicitly");

    const auto sessionLogs = root.getChildFile ("sessions");
    sessionLogs.createDirectory();
    const auto sourceInstance = juce::Uuid().toString();
    const auto previousSession = juce::Uuid().toString();
    auto sessionFile = [&] (const juce::String& session, const juce::String& instance,
                            int ageSeconds, const juce::String& sessionHeader)
    {
        const auto file = sessionLogs.getChildFile ("rookeq-v2-" + session + "-" + instance + ".log");
        file.replaceWithText (sessionHeader + " session=" + session + " instance=" + instance + "\nevent=fixture\n");
        file.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::seconds (ageSeconds));
        return file;
    };
    const auto sourceLog = sessionFile (D::sessionId(), sourceInstance, 60, header);
    const auto siblingLog = sessionFile (D::sessionId(), juce::Uuid().toString(), 30, header);
    const auto previousLog = sessionFile (previousSession, juce::Uuid().toString(), 120, header);
    const auto previousSibling = sessionFile (previousSession, juce::Uuid().toString(), 150, header);
    const auto olderLog = sessionFile (juce::Uuid().toString(), juce::Uuid().toString(), 3600, header);
    const auto otherHost = sessionFile (juce::Uuid().toString(), juce::Uuid().toString(), 10, header.replace ("host=", "host=other-"));
    const auto otherIdentity = sessionFile (juce::Uuid().toString(), juce::Uuid().toString(), 15, header.replace ("identity=", "identity=other-"));
    const auto oversizedLog = sessionFile (juce::Uuid().toString(), juce::Uuid().toString(), 5, header);
    oversizedLog.appendText (juce::String::repeatedString ("x", int (D::maxFileBytes)));
    const D::ProblemDetails details { juce::Uuid().toString(), "session selection fixture", {}, sourceInstance };
    const auto limitedReport = root.getChildFile ("sessions.zip");
    expect (D::createReport (sessionLogs, limitedReport, header, &details).wasOk(), "problem report selects related sessions");
    auto archiveNames = [] (const juce::File& file)
    {
        juce::StringArray names;
        juce::ZipFile archive (file);
        for (int i = 0; i < archive.getNumEntries(); ++i) names.add (archive.getEntry (i)->filename);
        return names;
    };
    const auto selected = archiveNames (limitedReport);
    expect (selected.size() == 6 && selected.contains ("logs/" + previousLog.getFileName())
            && selected.contains ("logs/" + previousSibling.getFileName()), "both instances from the most recent matching previous session are included");
    expect (selected.size() >= 2 && selected[0] == "logs/" + sourceLog.getFileName() && selected[1] == "logs/" + siblingLog.getFileName(),
            "reporting instance and current session precede previous-session logs regardless of modification order");
    expect (! selected.contains ("logs/" + olderLog.getFileName()) && ! selected.contains ("logs/" + otherHost.getFileName())
            && ! selected.contains ("logs/" + otherIdentity.getFileName()) && ! selected.contains ("logs/" + oversizedLog.getFileName()),
            "older sessions, other hosts, other identities and oversized candidates are excluded");
    const auto fullReport = root.getChildFile ("all-sessions.zip");
    expect (D::createReport (sessionLogs, fullReport, header).wasOk()
            && archiveNames (fullReport).contains ("logs/" + olderLog.getFileName())
            && archiveNames (fullReport).contains ("logs/" + otherHost.getFileName()), "full diagnostic export retains recent history");

   #if ROOKEQ_ENABLE_LOGGING
    const auto live = root.getChildFile ("live");
    live.createDirectory();
    const auto expired = live.getChildFile (name (99));
    expired.replaceWithText ("expired fixture\n");
    expired.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (8));
    const auto unrelated = live.getChildFile ("keep.txt");
    unrelated.replaceWithText ("unrelated file\n");
    const auto unrelatedContents = unrelated.loadFileAsString();
    auto p = std::make_unique<RookEQProcessor>();
    auto second = std::make_unique<RookEQProcessor>();
    auto& firstLog = p->diagnostics();
    auto& secondLog = second->diagnostics();
    firstLog.start ({ { "b1_gain", p->state().getRawParameterValue ("b1_gain") } }, live, 20);
    secondLog.start ({}, live, 20);
    const auto firstFile = firstLog.logFile(), secondFile = secondLog.logFile();
    expect (firstFile != secondFile && firstLog.instanceId() != secondLog.instanceId(), "simultaneous instances use distinct files and IDs");
    p->setRateAndBufferSizeDetails (48000, 256);
    p->prepareToPlay (48000, 256);
    juce::AudioBuffer<float> buffer (2, 256);
    buffer.clear();
    juce::MidiBuffer midi;
    p->processBlock (buffer, midi);
    p->state().getParameter ("b1_gain")->setValueNotifyingHost (0.75f);
    firstLog.writeSnapshot ("editor event", {});
    auto waitFor = [] (auto condition)
    {
        for (int i = 0; i < 250; ++i) { if (condition()) return true; juce::Thread::sleep (20); }
        return false;
    };
    expect (waitFor ([&] { const auto text = firstFile.loadFileAsString(); return text.contains ("sr=48000 blocks=1")
        && text.contains ("b1_gain=15.00000") && text.contains ("editor event"); }), "processor telemetry and settings persist without any editor");
    expect (waitFor ([&] { return secondFile.loadFileAsString().contains ("instance=" + secondLog.instanceId()); }), "second instance collects independently");
    expect (waitFor ([&] { return ! expired.exists(); }) && unrelated.loadFileAsString() == unrelatedContents,
            "background logging automatically expires owned logs and preserves unrelated files");
    firstLog.stop();
    firstFile.replaceWithText (juce::String::repeatedString ("x", int (D::maxFileBytes - 100)));
    firstLog.start ({}, live, 20);
    expect (waitFor ([&] { return firstFile.getSiblingFile (firstFile.getFileNameWithoutExtension() + ".previous.log").exists(); }), "size limit rotates the active log");
    firstLog.stop();
    secondLog.stop();
    expect (firstFile.getSize() <= D::maxFileBytes && firstFile.loadFileAsString().contains ("processor closed"), "rotation stays bounded and teardown flushes");
    const auto snapshot = firstLog.snapshot ("fallback-counter-check", {});
    expect (snapshot.contains ("designScope=module"), "fallback scope is retained");
    const char* fields[] = { "bellOrfanidisUnavailable", "bellMatchedUnavailable", "bellRbjOnly",
                            "bellBlendFallback", "shelfHandover", "shelfGuardFallback" };
    for (int i = 0; i < 6; ++i)
        expect (snapshot.contains (" " + juce::String (fields[i]) + "="
            + juce::String (rookeq::design::fallbackCount (rookeq::design::Fallback (i)).load()) + " "), "fallback counters retained");

    D reporting;
    reporting.start ({}, root.getChildFile ("reporting-logs"), 20);
    expect (waitFor ([&] { return reporting.logFile().existsAsFile(); }), "reporting fixture is collecting");
    using Reporter = rookeq::ProblemReporter;
    {
        struct Fragmented final : juce::MemoryInputStream
        {
            using juce::MemoryInputStream::MemoryInputStream;
            int read (void* destination, int bytes) override { return juce::MemoryInputStream::read (destination, juce::jmin (bytes, 3)); }
        };
        const juce::String response = "{\"reference\":\"RQ-42\"}";
        Fragmented stream (response.toRawUTF8(), response.getNumBytesAsUTF8(), true);
        std::atomic<bool> cancelled { false };
        expect (RookEQProblemReporterTestAccess::response (stream, cancelled) == response, "fragmented network replies are read completely");
        const auto large = juce::String::repeatedString ("x", 4096);
        juce::MemoryInputStream oversized (large.toRawUTF8(), large.getNumBytesAsUTF8(), true);
        expect (RookEQProblemReporterTestAccess::response (oversized, cancelled).isEmpty(), "oversized network replies are rejected");
        cancelled.store (true);
        stream.setPosition (0);
        expect (RookEQProblemReporterTestAccess::response (stream, cancelled).isEmpty() && stream.getPosition() == 0,
                "cancelled responses are not read");
    }
    const auto outbox = root.getChildFile ("outbox");
    std::atomic<int> networkCalls { 0 }, replyMode { 0 };
    juce::String sent;
    auto transport = [&] (const juce::String& body, const std::atomic<bool>&)
    {
        ++networkCalls;
        sent = body;
        const auto id = juce::JSON::parse (body)["id"].toString();
        if (replyMode == 0) return Reporter::Reply {};
        return Reporter::Reply { 200, "{\"id\":\"" + (replyMode == 1 ? juce::String::repeatedString ("0", 32) : id)
            + "\",\"reference\":\"RQ-42\"}" };
    };
    juce::String retainedId, originalRequest;
    {
        Reporter reporter (reporting, outbox, transport);
        auto settled = [&] { return waitFor ([&] { return ! reporter.state().busy; }); };
        expect (reporter.create (" ", {}) && settled() && networkCalls == 0, "empty description never sends");
        const auto badImage = root.getChildFile ("not-an-image.png");
        badImage.replaceWithText ("private content, not a PNG");
        expect (reporter.create ("test", badImage) && settled() && networkCalls == 0, "invalid screenshot cannot be uploaded");
        const auto screenshot = root.getChildFile ("personal-screenshot-name.png");
        {
            juce::Image picture (juce::Image::RGB, 32, 20, true);
            juce::Graphics g (picture); g.fillAll (juce::Colours::red);
            juce::FileOutputStream stream (screenshot);
            juce::PNGImageFormat().writeImageToStream (picture, stream);
            stream.writeText ("private-metadata-marker", false, false, nullptr);
        }
        expect (reporter.create ("Expected audio. Actual silence after A/B. Intentionally typed C:/example.", screenshot), "problem submission starts");
        expect (! reporter.create ("duplicate", {}), "simultaneous problem submission is refused");
        expect (settled() && networkCalls == 1 && reporter.state().drafts.size() == 1, "network failure preserves a retryable report");
        retainedId = reporter.state().id;
        originalRequest = sent;
        const auto data = juce::JSON::parse (sent);
        expect (Reporter::validId (retainedId) && data["description"].toString().contains ("C:/example"), "tester description is explicit content and has a stable report ID");
        expect (sent.getNumBytesAsUTF8() < Reporter::maxRequestBytes && data["summary"].toString().contains ("build="), "submission includes bounded diagnostics and build identity");
        juce::MemoryOutputStream archive;
        expect (juce::Base64::convertFromBase64 (archive, data["archive"].toString()), "request contains a valid archive encoding");
        juce::MemoryInputStream zipInput (archive.getData(), archive.getDataSize(), false);
        juce::ZipFile problemZip (zipInput);
        bool hasProblem = false, hasScreenshot = false, privateMetadata = false;
        for (int i = 0; i < problemZip.getNumEntries(); ++i)
        {
            const auto nameInZip = problemZip.getEntry (i)->filename;
            std::unique_ptr<juce::InputStream> entry (problemZip.createStreamForEntry (i));
            if (entry == nullptr)
            {
                expect (false, "report archive entry is readable");
                continue;
            }
            juce::MemoryBlock bytes;
            entry->readIntoMemoryBlock (bytes);
            privateMetadata |= nameInZip.contains ("personal");
            if (bytes.getSize() == 0) continue;
            const std::string content (static_cast<const char*> (bytes.getData()), bytes.getSize());
            hasProblem |= nameInZip == "problem.txt" && content.find ("Expected audio") != std::string::npos
                && content.find (retainedId.toStdString()) != std::string::npos;
            hasScreenshot |= nameInZip == "screenshot.jpg" && juce::ImageFileFormat::loadFrom (bytes.getData(), bytes.getSize()).isValid();
            privateMetadata |= content.find ("private-metadata-marker") != std::string::npos;
        }
        expect (hasProblem && hasScreenshot && ! privateMetadata, "ZIP includes description and re-encoded screenshot without filename or source metadata");
        const auto exported = root.getChildFile ("problem.zip");
        expect (reporter.exportDraft (retainedId, exported) && settled() && exported.existsAsFile() && networkCalls == 1,
                "saved report exports offline without a network request");
        const auto size = exported.getSize();
        expect (reporter.exportDraft (retainedId, exported) && settled() && exported.getSize() == size,
                "problem export refuses to overwrite an existing ZIP");
        replyMode = 1;
        expect (reporter.retry (retainedId) && settled() && reporter.state().reference.isEmpty()
                && reporter.state().drafts.size() == 1, "mismatched receipt cannot claim success or delete a draft");
        expect (sent == originalRequest, "retry uses byte-identical saved contents");
    }
    {
        replyMode = 2;
        Reporter reopened (reporting, outbox, transport);
        expect (waitFor ([&] { return reopened.state().drafts.size() == 1; }) && networkCalls == 2,
                "reopened reporter discovers saved reports without sending automatically");
        expect (reopened.retry (retainedId) && waitFor ([&] { return ! reopened.state().busy; })
                && reopened.state().reference == "RQ-42" && reopened.state().drafts.empty(),
                "confirmed receipt removes the saved draft after restart");
        expect (sent == originalRequest, "restart retry preserves request ID and attachment bytes");
    }
    {
        std::atomic<bool> sending { false };
        auto closing = std::make_unique<Reporter> (reporting, outbox,
            [&] (const juce::String&, const std::atomic<bool>& cancelled)
            {
                sending.store (true);
                while (! cancelled.load()) juce::Thread::sleep (5);
                return Reporter::Reply {};
            });
        expect (closing->create ("Close while sending", {}) && waitFor ([&] { return sending.load(); }), "closure fixture reaches transport");
        const auto began = juce::Time::getMillisecondCounterHiRes();
        closing.reset();
        expect (juce::Time::getMillisecondCounterHiRes() - began < 2000, "reporter destruction cancels the transport and joins it");
        expect (outbox.findChildFiles (juce::File::findFiles, false, "*.json").size() == 1, "shutdown preserves an unconfirmed report");
    }
    {
        Reporter immediate (reporting, root.getChildFile ("immediate-close"), transport);
        immediate.create ("Close immediately after Send", {});
    }
    expect (root.getChildFile ("immediate-close").findChildFiles (juce::File::findFiles, false, "*.json").size() == 1,
            "shutdown persists an accepted request even before preparation starts");
    reporting.stop();
   #else
    D disabled;
    disabled.start ({}, root.getChildFile ("disabled"), 20);
    disabled.writeSnapshot ("must not write", {});
    expect (! root.getChildFile ("disabled").exists() && disabled.logFile() == juce::File(), "production configuration does not collect logs");
   #endif
    expect (root.deleteRecursively(), "temporary fixture directory is cleaned");
}
