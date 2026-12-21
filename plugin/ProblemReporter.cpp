#include "ProblemReporter.h"

#ifndef ROOKEQ_REPORT_URL
 #define ROOKEQ_REPORT_URL ""
#endif

namespace rookeq
{
namespace
{
juce::Result screenshotBytes (const juce::File& file, juce::MemoryBlock& result)
{
    if (file == juce::File()) return juce::Result::ok();
    if (file.isSymbolicLink() || ! file.existsAsFile() || file.getSize() > 5 * 1024 * 1024)
        return juce::Result::fail ("Choose a PNG screenshot smaller than 5 MB.");
    juce::MemoryBlock bytes;
    if (! file.loadFileAsData (bytes) || bytes.getSize() < 24)
        return juce::Result::fail ("The screenshot could not be read. Choose another PNG.");
    const auto* data = static_cast<const unsigned char*> (bytes.getData());
    const unsigned char signature[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (std::memcmp (data, signature, 8) != 0 || std::memcmp (data + 12, "IHDR", 4) != 0)
        return juce::Result::fail ("The screenshot must be a PNG image.");
    const auto width = juce::ByteOrder::bigEndianInt (data + 16);
    const auto height = juce::ByteOrder::bigEndianInt (data + 20);
    if (width == 0 || height == 0 || width > 8192 || height > 8192 || uint64_t (width) * height > 16777216)
        return juce::Result::fail ("The screenshot is too large. Choose an image up to 16 megapixels.");
    juce::MemoryInputStream input (bytes, false);
    auto image = juce::PNGImageFormat().decodeImage (input);
    if (! image.isValid()) return juce::Result::fail ("The PNG screenshot is damaged.");
    const auto scale = juce::jmin (1.0, 1600.0 / juce::jmax (image.getWidth(), image.getHeight()));
    image = image.rescaled (juce::jmax (1, int (image.getWidth() * scale)), juce::jmax (1, int (image.getHeight() * scale)));
    juce::Image opaque (juce::Image::RGB, image.getWidth(), image.getHeight(), true);
    { juce::Graphics g (opaque); g.fillAll (juce::Colours::white); g.drawImageAt (image, 0, 0); }
    juce::MemoryOutputStream output (result, false);
    juce::JPEGImageFormat jpeg;
    jpeg.setQuality (0.8f);
    if (! jpeg.writeImageToStream (opaque, output) || result.getSize() > 1024 * 1024)
        return juce::Result::fail ("The screenshot is too detailed. Crop it and try again.");
    return juce::Result::ok();
}

juce::var readDraft (const juce::File& file)
{
    if (file.isSymbolicLink() || file.getSize() > ProblemReporter::maxRequestBytes) return {};
    auto data = juce::JSON::parse (file.loadFileAsString());
    if (int (data["schema"]) != 1 || ! ProblemReporter::validId (data["id"].toString())
        || data["id"].toString() != file.getFileNameWithoutExtension()
        || data["description"].toString().trim().isEmpty()) return {};
    return data;
}
}

ProblemReporter::ProblemReporter (Diagnostics& d, juce::File path, Transport t)
    : Thread ("Rook EQ problem reports"), diagnostics (d), directory (std::move (path)), transport (std::move (t))
{
    if (! startThread (juce::Thread::Priority::low))
        current.message = "Reporting could not start. Reopen the plugin and try again.";
}

ProblemReporter::~ProblemReporter()
{
    cancelled.store (true);
    signalThreadShouldExit();
    std::shared_ptr<juce::WebInputStream> active;
    { const juce::ScopedLock lock (mutex); active = connection; }
    if (active != nullptr) active->cancel();
    notify();
    stopThread (-1);
}

juce::File ProblemReporter::outboxDirectory() { return Diagnostics::logDirectory().getSiblingFile ("Reports"); }
bool ProblemReporter::endpointConfigured()
{
    const juce::URL url (ROOKEQ_REPORT_URL);
    return url.getScheme() == "https" && url.getDomain().isNotEmpty();
}
bool ProblemReporter::validId (const juce::String& id) { return id.length() == 32 && id.containsOnly ("0123456789abcdef"); }
ProblemReporter::State ProblemReporter::state() const { const juce::ScopedLock lock (mutex); return current; }

bool ProblemReporter::enqueue (Task task)
{
    const juce::ScopedLock lock (mutex);
    if (! isThreadRunning() || current.busy) return false;
    pending = std::move (task);
    hasTask = current.busy = true;
    current.reference.clear();
    current.message = "Preparing report...";
    ++current.revision;
    notify();
    return true;
}

bool ProblemReporter::create (const juce::String& description, const juce::File& screenshot, const juce::File& destination)
{
    return enqueue ({ juce::Uuid().toString(), description.trim(), screenshot, destination, true });
}
bool ProblemReporter::retry (const juce::String& id) { return validId (id) && enqueue ({ id, {}, {}, {}, false }); }
bool ProblemReporter::exportDraft (const juce::String& id, const juce::File& destination)
{
    return validId (id) && destination != juce::File() && enqueue ({ id, {}, {}, destination, false });
}

void ProblemReporter::refreshDrafts()
{
    std::vector<Draft> drafts;
    if (! directory.isSymbolicLink())
        for (const auto& file : directory.findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            if ((int) drafts.size() >= maxDrafts) break;
            const auto data = readDraft (file);
            if (! data.isVoid()) drafts.push_back ({ data["id"].toString(), data["description"].toString() });
        }
    const juce::ScopedLock lock (mutex);
    current.drafts = std::move (drafts);
    ++current.revision;
}

void ProblemReporter::finish (const juce::String& message, const juce::String& id, const juce::String& reference)
{
    refreshDrafts();
    const juce::ScopedLock lock (mutex);
    current.busy = false;
    current.message = message;
    current.id = id;
    current.reference = reference;
    ++current.revision;
}

void ProblemReporter::run()
{
    refreshDrafts();
    for (;;)
    {
        Task task;
        bool work = false;
        { const juce::ScopedLock lock (mutex); work = hasTask; task = pending; hasTask = false; }
        if (work) execute (task);
        if (threadShouldExit()) break;
        wait (200);
    }
}

void ProblemReporter::execute (const Task& task)
{
    const auto file = directory.getChildFile (task.id + ".json");
    if (directory.isSymbolicLink() || directory.createDirectory().failed())
        return finish ("The saved-report folder is unavailable. Check disk space and permissions.");
    auto data = juce::var();
    if (task.fresh)
    {
        if (task.description.isEmpty() || task.description.length() > 4000)
            return finish ("Describe the problem using 1 to 4000 characters.");
        juce::InterProcessLock outboxLock ("RookEQ-reports-" + juce::String::toHexString (directory.getFullPathName().hashCode64()));
        if (! outboxLock.enter (1000)) return finish ("Another report is being prepared. Please retry.");
        struct Unlock { juce::InterProcessLock& lock; ~Unlock() { lock.exit(); } } unlock { outboxLock };
        if (directory.findChildFiles (juce::File::findFiles, false, "*.json").size() >= maxDrafts)
            return finish ("Ten reports are saved on this computer. Retry a saved report before creating another.");
        Diagnostics::ProblemDetails details { task.id, task.description, {}, diagnostics.instanceId() };
        const auto screenshot = screenshotBytes (task.screenshot, details.screenshot);
        if (screenshot.failed()) return finish (screenshot.getErrorMessage());
        const auto summary = diagnostics.reportSummary();
        juce::TemporaryFile archive (directory.getChildFile (task.id + ".zip"));
        const auto saved = Diagnostics::createReport (diagnostics.logFile().getParentDirectory(), archive.getFile(), summary, &details);
        if (saved.failed()) return finish (saved.getErrorMessage());
        juce::MemoryBlock bytes;
        if (archive.getFile().getSize() > maxArchiveBytes || ! archive.getFile().loadFileAsData (bytes))
            return finish ("The report is too large. Remove the screenshot or export diagnostics separately.");
        auto* object = new juce::DynamicObject();
        data = object;
        object->setProperty ("schema", 1);
        object->setProperty ("id", task.id);
        object->setProperty ("description", task.description);
        object->setProperty ("summary", Diagnostics::redact (summary));
        object->setProperty ("archive", juce::Base64::toBase64 (bytes.getData(), bytes.getSize()));
        juce::TemporaryFile temporary (file);
        if (! temporary.getFile().replaceWithText (juce::JSON::toString (data, true))
            || file.exists() || ! temporary.getFile().moveFileTo (file))
            return finish ("The report could not be saved for retry. Check disk space and permissions.");
    }
    else data = readDraft (file);
    if (data.isVoid()) return finish ("This saved report is missing or damaged. Start a new report.");
    if (task.destination != juce::File())
    {
        if (task.destination.exists() || task.destination.isAChildOf (directory))
            return finish ("Choose a new ZIP filename outside the saved-report folder.", task.id);
        juce::MemoryOutputStream bytes;
        if (! juce::Base64::convertFromBase64 (bytes, data["archive"].toString()) || bytes.getDataSize() > maxArchiveBytes)
            return finish ("The saved report is damaged.", task.id);
        juce::TemporaryFile temporary (task.destination);
        if (! temporary.getFile().replaceWithData (bytes.getData(), bytes.getDataSize())
            || task.destination.exists() || ! temporary.getFile().moveFileTo (task.destination))
            return finish ("Could not save the ZIP. Choose a writable folder and a new filename.", task.id);
        return finish ("ZIP saved. Nothing has been sent. You can still send this saved report later.", task.id);
    }
    if (! transport && ! endpointConfigured())
        return finish ("Direct sending is not configured in this build. Your report is saved; export a ZIP for now.", task.id);
    { const juce::ScopedLock lock (mutex); current.message = "Sending report..."; ++current.revision; }
    if (threadShouldExit()) return;
    const auto request = juce::JSON::toString (data, true);
    const auto reply = transport ? transport (request, cancelled) : post (request);
    if (threadShouldExit()) return;
    const auto response = juce::JSON::parse (reply.body);
    const auto reference = response["reference"].toString();
    if (reply.status == 200 && response["id"].toString() == task.id
        && reference.startsWith ("RQ-") && reference.substring (3).containsOnly ("0123456789") && reference.length() > 3)
    {
        const bool removed = file.deleteFile();
        return finish ("Report " + reference + " received. Thank you."
            + (removed ? "" : " The local copy could not be removed; retrying will return the same receipt."), {}, reference);
    }
    if (reply.status == 202)
        return finish ("Delivery is being confirmed. Your report is saved; use Retry to check again.", task.id);
    if (reply.status == 429)
        return finish ("Reporting is temporarily busy. Your report is saved; retry later.", task.id);
    finish ("Could not confirm delivery. Your report is saved; check your connection and retry.", task.id);
}

ProblemReporter::Reply ProblemReporter::post (const juce::String& request)
{
    auto stream = std::make_shared<juce::WebInputStream> (juce::URL (ROOKEQ_REPORT_URL).withPOSTData (request), true);
    stream->withExtraHeaders ("Content-Type: application/json\r\nAccept: application/json\r\n")
        .withConnectionTimeout (10000).withNumRedirectsToFollow (0);
    { const juce::ScopedLock lock (mutex); if (cancelled.load()) return {}; connection = stream; }
    Reply reply;
    if (stream->connect (nullptr))
    {
        reply.status = stream->getStatusCode();
        reply.body = readResponse (*stream, cancelled);
    }
    { const juce::ScopedLock lock (mutex); connection.reset(); }
    return reply;
}

juce::String ProblemReporter::readResponse (juce::InputStream& stream, const std::atomic<bool>& cancelled)
{
    char bytes[4096] {};
    int size = 0;
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 20000;
    while (! cancelled.load() && size < 4096 && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        const auto received = stream.read (bytes + size, 4096 - size);
        if (received <= 0) return juce::String::fromUTF8 (bytes, size);
        size += received;
    }
    return {};
}
}
