#include "plugin/Diagnostics.h"
#include "DiagnosticBuild.h"

namespace rookeq
{
namespace
{
juce::String lockName (const juce::File& directory)
{
    return "RookEQ-diagnostics-" + juce::String::toHexString (directory.getFullPathName().hashCode64());
}

struct DirectoryLock
{
    DirectoryLock (const juce::File& directory, int timeout) : lock (lockName (directory)), held (lock.enter (timeout)) {}
    ~DirectoryLock() { if (held) lock.exit(); }
    juce::InterProcessLock lock;
    bool held;
};

bool ownedLog (const juce::File& file)
{
    auto name = file.getFileName();
    if (! name.startsWith ("rookeq-v2-") || ! name.endsWith (".log") || file.isSymbolicLink())
        return false;
    name = name.substring (10).dropLastCharacters (4);
    if (name.endsWith (".previous")) name = name.dropLastCharacters (9);
    return name.length() == 65 && name[32] == '-'
        && name.removeCharacters ("-").length() == 64
        && name.removeCharacters ("-").containsOnly ("0123456789abcdef");
}

juce::String hostIdentity (const juce::String& header)
{
    const auto contextEnd = header.indexOf (" | os=");
    const auto identityStart = header.indexOf (" identity=");
    const auto buildStart = header.indexOf (" build=");
    if (! header.startsWith ("session | host=") || contextEnd < 0
        || identityStart < 0 || buildStart <= identityStart) return {};
    return header.substring (0, contextEnd) + header.substring (identityStart, buildStart);
}

juce::Array<juce::File> problemLogs (const juce::File& directory, const juce::String& sourceInstance)
{
    auto files = Diagnostics::logFiles (directory);
    const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::days (Diagnostics::retentionDays);
    files.removeIf ([&] (const juce::File& file)
    {
        return file.getLastModificationTime() < cutoff || file.getSize() > Diagnostics::maxFileBytes;
    });
    const auto current = Diagnostics::sessionId();
    const auto context = hostIdentity (Diagnostics::sessionHeader());
    juce::String previous;
    for (const auto& file : files)
    {
        const auto session = file.getFileName().substring (10, 42);
        if (session == current) continue;
        juce::FileInputStream stream (file);
        char buffer[2048] {};
        const auto bytes = stream.read (buffer, sizeof (buffer));
        if (bytes > 0 && context.isNotEmpty()
            && hostIdentity (juce::String::fromUTF8 (buffer, bytes).upToFirstOccurrenceOf ("\n", false, false)) == context)
        {
            previous = session;
            break;
        }
    }
    juce::Array<juce::File> selected;
    for (int priority = 0; priority < 3; ++priority)
        for (const auto& file : files)
        {
            const auto name = file.getFileName();
            const auto session = name.substring (10, 42);
            if (session != current && (previous.isEmpty() || session != previous)) continue;
            const int rank = session != current ? 2
                : (sourceInstance.isNotEmpty() && name.substring (43, 75) == sourceInstance ? 0 : 1);
            if (rank == priority) selected.add (file);
        }
    return selected;
}

void addText (juce::ZipFile::Builder& zip, const juce::String& name, const juce::String& text)
{
    zip.addEntry (std::make_unique<juce::MemoryInputStream> (text.toRawUTF8(), text.getNumBytesAsUTF8(), true),
                  6, name, juce::Time::getCurrentTime());
}
}

struct Diagnostics::Worker final : juce::Thread, private juce::AsyncUpdater
{
    Worker (Diagnostics& ownerIn, Parameters parametersIn, juce::File directoryIn, int intervalIn)
        : Thread ("Rook EQ diagnostics"), owner (ownerIn), parameters (std::move (parametersIn)),
          directory (std::move (directoryIn)), interval (juce::jmax (20, intervalIn)) {}
    ~Worker() override { stopThread (-1); cancelPendingUpdate(); }

    void handleAsyncUpdate() override
    {
        ExportCallback completion;
        auto result = juce::Result::ok();
        { const juce::ScopedLock lock (queueLock);
          completion = std::move (completedCallback);
          result = completedResult; }
        exporting.store (false);
        if (completion) completion (result);
    }

    juce::File file() const
    {
        return directory.getChildFile ("rookeq-v2-" + sessionId() + "-" + owner.instance + ".log");
    }

    juce::String parameterDump() const
    {
        juce::String result;
        for (const auto& [name, value] : parameters)
            if (value != nullptr) result << name << "=" << juce::String (value->load (std::memory_order_relaxed), 5) << " ";
        return result;
    }

    bool append (const juce::String& text)
    {
        DirectoryLock lock (directory, 100);
        if (! lock.held) return false;
        if (directory.createDirectory().failed() || directory.isSymbolicLink()) return false;
        const auto current = file();
        if (current.isSymbolicLink()) return false;
        if (current.getSize() + juce::int64 (text.getNumBytesAsUTF8()) + 2048 > maxFileBytes)
        {
            const auto previous = current.getSiblingFile (current.getFileNameWithoutExtension() + ".previous.log");
            if (previous.isSymbolicLink() || ! previous.deleteFile() || ! current.moveFileTo (previous)) return false;
        }
        const auto header = current.existsAsFile() ? juce::String()
            : sessionHeader() + " session=" + sessionId() + " instance=" + owner.instance + "\n";
        const bool written = current.appendText (header + text);
        return pruneOldSessions (directory) && written;
    }

    void run() override
    {
        auto next = juce::Time::getMillisecondCounterHiRes();
        while (! threadShouldExit())
        {
            juce::StringArray events;
            juce::File destination;
            ExportCallback completion;
            {
                const juce::ScopedLock lock (queueLock);
                events.swapWith (pending);
                destination = exportDestination;
                completion = std::move (exportCompletion);
                exportDestination = {};
            }
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (runtimeEnable().load (std::memory_order_relaxed))
            {
                if (now >= next || destination != juce::File())
                {
                    events.add (owner.snapshot ("processor heartbeat", parameterDump()));
                    next = now + interval;
                }
                for (const auto& event : events)
                {
                    storageOk = append (event);
                    if (! storageOk) ++writeFailures;
                }
            }
            if (completion)
            {
                const auto result = storageOk
                    ? createReport (directory, destination, owner.summary() + "\nCurrent parameters (sampled):\n"
                                    + parameterDump() + "\nDropped editor events=" + juce::String (dropped.load())
                                    + " writeFailures=" + juce::String (writeFailures) + "\n")
                    : juce::Result::fail ("Diagnostics could not be written. Check available disk space and folder permissions, then retry.");
                { const juce::ScopedLock lock (queueLock);
                  completedCallback = std::move (completion);
                  completedResult = result; }
                triggerAsyncUpdate();
            }
            wait (juce::jlimit (20, 1000, interval));
        }
        juce::StringArray last;
        { const juce::ScopedLock lock (queueLock); last.swapWith (pending); }
        if (runtimeEnable().load())
        {
            for (const auto& event : last) append (event);
            append (owner.snapshot ("processor closed", {}));
        }
    }

    Diagnostics& owner;
    Parameters parameters;
    juce::File directory;
    int interval;
    juce::CriticalSection queueLock;
    juce::StringArray pending;
    juce::File exportDestination;
    ExportCallback exportCompletion, completedCallback;
    juce::Result completedResult = juce::Result::ok();
    std::atomic<int> dropped { 0 };
    std::atomic<bool> exporting { false };
    bool storageOk = true;
    int writeFailures = 0;
};

Diagnostics::Diagnostics() = default;
Diagnostics::~Diagnostics() { stop(); }

std::atomic<bool>& Diagnostics::runtimeEnable()
{
    static std::atomic<bool> enabled { ROOKEQ_ENABLE_LOGGING != 0 };
    return enabled;
}

void Diagnostics::start (Parameters parameters, const juce::File& directory, int intervalMs)
{
   #if ROOKEQ_ENABLE_LOGGING
    if (worker == nullptr)
    {
        worker = std::make_unique<Worker> (*this, std::move (parameters), directory, intervalMs);
        if (! worker->startThread (juce::Thread::Priority::low)) worker.reset();
    }
   #else
    juce::ignoreUnused (parameters, directory, intervalMs);
   #endif
}

void Diagnostics::stop() { worker.reset(); }

void Diagnostics::writeSnapshot (const juce::String& note, const juce::String& paramDump)
{
    if (worker == nullptr || ! runtimeEnable().load (std::memory_order_relaxed)) return;
    const juce::ScopedLock lock (worker->queueLock);
    if (worker->pending.size() >= 64) { ++worker->dropped; return; }
    worker->pending.add (snapshot (note.substring (0, 2048), paramDump.substring (0, 8192)));
    worker->notify();
}

bool Diagnostics::exportReport (const juce::File& destination, ExportCallback completion)
{
    if (worker == nullptr || worker->exporting.exchange (true)) return false;
    { const juce::ScopedLock lock (worker->queueLock);
      worker->exportDestination = destination;
      worker->exportCompletion = std::move (completion); }
    worker->notify();
    return true;
}

juce::File Diagnostics::logFile() const { return worker != nullptr ? worker->file() : juce::File(); }

juce::String Diagnostics::sessionId()
{
    static const std::string id = juce::Uuid().toString().toStdString();
    return id;
}

juce::String Diagnostics::sessionHeader()
{
    const juce::PluginHostType host;
    juce::String result;
    result << "session | host=" << host.getHostDescription()
           << " hostVersion=unavailable format="
           << juce::AudioProcessor::getWrapperTypeDescription (juce::PluginHostType::getPluginLoadedAs())
           << " | os=" << juce::SystemStats::getOperatingSystemName()
          #if JUCE_ARM
           << " arch=arm64"
          #elif JUCE_64BIT
           << " arch=x86_64"
          #else
           << " arch=x86"
          #endif
          #if JUCE_DEBUG
           << " config=Debug"
          #else
           << " config=Release"
          #endif
           << " | plugin=" << JucePlugin_VersionString << " identity=" << JucePlugin_Name
           << " build=" << ROOKEQ_BUILD_ID << " diagnostics=" << int (ROOKEQ_ENABLE_LOGGING);
    return result;
}

juce::File Diagnostics::logDirectory()
{
    if (juce::PluginHostType::getPluginLoadedAs() == juce::AudioProcessor::wrapperType_Undefined)
        return juce::File::getCurrentWorkingDirectory().getChildFile ("build/diagnostic-fixtures");
   #if JUCE_WINDOWS
    const auto local = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (juce::File::isAbsolutePath (local)) return juce::File (local).getChildFile ("Red Rook/Rook EQ/Diagnostics");
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("AppData/Local/Red Rook/Rook EQ/Diagnostics");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Red Rook/Rook EQ/Diagnostics");
   #endif
}

juce::String Diagnostics::redact (const juce::String& text)
{
    auto lines = juce::StringArray::fromLines (text);
    for (auto& line : lines)
        if (line.containsAnyOf ("/\\")) line = "[path-bearing line excluded]";
    return lines.joinIntoString ("\n");
}

juce::String Diagnostics::snapshot (const juce::String& note, const juce::String& paramDump) const
{
    juce::String line;
    line << juce::Time::getCurrentTime().toISO8601 (true) << " | " << note
         << " | instance=" << instance << " sr=" << juce::String (sr.load(), 0)
         << " blocks=" << blocks.load() << " blockLen=" << minBlock.load() << ".." << maxBlock.load()
         << " bypassBlocks=" << bypassBlocks.load() << " nonFinite=" << nonFinite.load()
         << " peak=" << juce::String (peak.load(), 3)
         << " designRejects=" << design::rejectionCount().load() << " designScope=module";
    const char* names[] = { "bellOrfanidisUnavailable", "bellMatchedUnavailable", "bellRbjOnly",
                           "bellBlendFallback", "shelfHandover", "shelfGuardFallback" };
    for (int i = 0; i < 6; ++i)
        line << " " << names[i] << "=" << design::fallbackCount (design::Fallback (i)).load();
    line << " maxChunk=" << maxChunk.load() << " chunkOverruns=" << chunkOverruns.load()
         << " chunkCap=" << chunkCap.load() << "\n";
    if (paramDump.isNotEmpty()) line << "    params: " << paramDump << "\n";
    return redact (line);
}

juce::String Diagnostics::summary() const
{
    return "Rook EQ diagnostic report\n" + sessionHeader() + "\nsession=" + sessionId()
        + " instance=" + instance + "\n" + snapshot ("export requested", {})
        + "\nIncludes selected Rook EQ diagnostic logs and sampled plugin parameters.\n"
          "No audio, projects, preset names, personal paths or unrelated files are collected.\n"
          "Counters and parameters are sampled independently, not an exact session snapshot.\n"
          "Ordinary logs are not crash dumps. Host version is unavailable through the generic plugin API.\n";
}

juce::String Diagnostics::reportSummary() const
{
    return summary() + "\nCurrent parameters (sampled):\n"
        + (worker != nullptr ? worker->parameterDump() : "Diagnostics unavailable") + "\n";
}

juce::Array<juce::File> Diagnostics::logFiles (const juce::File& directory)
{
    auto files = directory.findChildFiles (juce::File::findFiles, false, "rookeq-v2-*.log");
    files.removeIf ([] (const juce::File& file) { return ! ownedLog (file); });
    struct NewestFirst
    {
        int compareElements (const juce::File& a, const juce::File& b) const
        {
            const auto delta = b.getLastModificationTime().toMilliseconds() - a.getLastModificationTime().toMilliseconds();
            return delta == 0 ? a.getFileName().compare (b.getFileName()) : (delta > 0 ? 1 : -1);
        }
    } order;
    files.sort (order);
    return files;
}

bool Diagnostics::pruneOldSessions (const juce::File& directory)
{
    bool ok = true;
    const auto files = logFiles (directory);
    const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::days (retentionDays);
    for (int i = 0; i < files.size(); ++i)
        if (i >= maxFiles || files[i].getLastModificationTime() < cutoff || files[i].getSize() > maxFileBytes)
            ok = files[i].deleteFile() && ok;
    return ok;
}

juce::Result Diagnostics::createReport (const juce::File& directory, const juce::File& destination,
                                       const juce::String& reportSummary, const ProblemDetails* problem)
{
    if (destination.exists() || destination.isAChildOf (directory))
        return juce::Result::fail ("Choose a new ZIP filename outside the diagnostics folder.");
    juce::ZipFile::Builder zip;
    int count = 0;
    int remaining = 512 * 1024;
    {
        DirectoryLock lock (directory, 1000);
        if (! lock.held) return juce::Result::fail ("Diagnostics are busy. Please retry.");
        if (directory.isSymbolicLink() || ! directory.isDirectory())
            return juce::Result::fail ("The diagnostics folder is unavailable.");
        const auto files = problem != nullptr ? problemLogs (directory, problem->sourceInstance) : logFiles (directory);
        for (const auto& file : files)
        {
            if (problem != nullptr && remaining <= 0) break;
            if (count >= maxFiles) break;
            if (file.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days (retentionDays)) continue;
            if (file.getSize() > maxFileBytes) continue;
            juce::FileInputStream stream (file);
            if (! stream.openedOk()) return juce::Result::fail ("A diagnostic log could not be read. Please retry.");
            juce::String contents;
            if (problem != nullptr)
            {
                const auto bytes = juce::jmin<juce::int64> (remaining, juce::jmin<juce::int64> (file.getSize(), 64 * 1024));
                const auto offset = file.getSize() - bytes;
                stream.setPosition (offset);
                juce::MemoryBlock block;
                stream.readIntoMemoryBlock (block, (juce::ssize_t) bytes);
                const auto* start = static_cast<const char*> (block.getData());
                auto length = (int) block.getSize();
                if (offset > 0)
                {
                    const auto* newline = static_cast<const char*> (std::memchr (start, '\n', size_t (length)));
                    const auto skipped = newline != nullptr ? int (newline - start) + 1 : length;
                    start += skipped;
                    length -= skipped;
                }
                contents = juce::String::fromUTF8 (start, length);
                remaining -= (int) bytes;
            }
            else contents = stream.readString();
            if (stream.getStatus().failed()) return juce::Result::fail ("A diagnostic log could not be read. Please retry.");
            addText (zip, "logs/" + file.getFileName(), redact (contents));
            ++count;
        }
    }
    if (count == 0) return juce::Result::fail ("No recent diagnostic logs are available yet. Retry after a few seconds.");
    addText (zip, "summary.txt", redact (reportSummary) + "\nRecent log files=" + juce::String (count) + "\n");
    if (problem != nullptr)
    {
        addText (zip, "problem.txt", "Report ID: " + problem->id + "\n\n" + problem->description
            + "\n\nDiagnostic excerpts: current session first, then the most recent previous session from the same host.\n"
              "The reporting instance takes priority. Up to 64 KiB per file and 512 KiB total.\n"
              "Description and optional screenshot were supplied by the tester.\n");
        if (problem->screenshot.getSize() != 0)
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (problem->screenshot, true), 0,
                          "screenshot.jpg", juce::Time::getCurrentTime());
    }
    juce::TemporaryFile temporary (destination);
    {
        juce::FileOutputStream stream (temporary.getFile());
        if (! stream.openedOk() || ! zip.writeToStream (stream, nullptr))
            return juce::Result::fail ("Could not save the report. Check disk space and choose a writable folder.");
        stream.flush();
        if (stream.getStatus().failed()) return juce::Result::fail ("The report could not be written completely.");
    }
    if (destination.exists() || ! temporary.getFile().moveFileTo (destination))
        return juce::Result::fail ("Could not finish saving the report. Choose a new filename and retry.");
    return juce::Result::ok();
}
}
