#include "plugin/UpdateChecker.h"

#include <juce_data_structures/juce_data_structures.h>
#include <array>
#include <cstring>
#include <optional>

#if JUCE_WINDOWS
 #include <windows.h>
 #include <winhttp.h>
#endif

namespace rookeq
{
namespace
{
constexpr int maxBytes = 128 * 1024;
constexpr juce::int64 week = 7 * 24 * 60 * 60 * 1000LL;

#if JUCE_WINDOWS
struct Request
{
    HANDLE drained = CreateEventW (nullptr, TRUE, FALSE, nullptr);
    HINTERNET session = nullptr, connection = nullptr, request = nullptr;
    juce::WaitableEvent ready;
    DWORD status = 0, bytes = 0;
    bool registered = false;
    std::array<char, 8192> buffer;
    const double deadline = juce::Time::getMillisecondCounterHiRes() + 8000.0;

    ~Request()
    {
        if (request) WinHttpCloseHandle (request);
        if (connection) WinHttpCloseHandle (connection);
        if (session) WinHttpCloseHandle (session);
        if (registered) WaitForSingleObject (drained, INFINITE);
        if (drained) CloseHandle (drained);
    }

    static void CALLBACK completed (HINTERNET, DWORD_PTR context, DWORD event, void*, DWORD length)
    {
        auto& self = *reinterpret_cast<Request*> (context);
        self.status = event;
        self.bytes = length;
        self.ready.signal();
    }

    bool wait (DWORD expected)
    {
        while (! juce::Thread::currentThreadShouldExit()
               && juce::Time::getMillisecondCounterHiRes() < deadline)
            if (ready.wait (40)) return status == expected;
        return false;
    }

    juce::String get()
    {
        session = WinHttpOpen (L"RookEQ-UpdateCheck", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
        if (! session || ! drained
            || ! WinHttpSetOption (session, WINHTTP_OPTION_UNLOAD_NOTIFY_EVENT, &drained, sizeof drained))
            return {};
        registered = true;
        if (! WinHttpSetTimeouts (session, 3000, 3000, 3000, 3000)) return {};
        connection = WinHttpConnect (session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (! connection) return {};
        request = WinHttpOpenRequest (connection, L"GET", L"/repos/cwagoner78/RookEQ/releases/latest",
                                      nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        DWORD disabled = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION;
        constexpr DWORD events = WINHTTP_CALLBACK_FLAG_SENDREQUEST_COMPLETE | WINHTTP_CALLBACK_FLAG_HEADERS_AVAILABLE
                               | WINHTTP_CALLBACK_FLAG_READ_COMPLETE | WINHTTP_CALLBACK_FLAG_REQUEST_ERROR;
        if (! request || ! WinHttpSetOption (request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled)
            || WinHttpSetStatusCallback (request, completed, events, 0) == WINHTTP_INVALID_STATUS_CALLBACK
            || ! WinHttpSendRequest (request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA,
                                     0, 0, reinterpret_cast<DWORD_PTR> (this))
            || ! wait (WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE)
            || ! WinHttpReceiveResponse (request, nullptr)
            || ! wait (WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE))
            return {};

        DWORD code = 0, size = sizeof code;
        if (! WinHttpQueryHeaders (request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                   WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX)
            || code != 200) return {};

        juce::MemoryOutputStream body;
        for (;;)
        {
            if (! WinHttpReadData (request, buffer.data(), DWORD (buffer.size()), nullptr)
                || ! wait (WINHTTP_CALLBACK_STATUS_READ_COMPLETE)
                || body.getDataSize() + bytes > maxBytes) return {};
            if (bytes == 0) break;
            body.write (buffer.data(), bytes);
        }
        const auto* data = static_cast<const char*> (body.getData());
        const auto count = body.getDataSize();
        if (count == 0 || std::memchr (data, 0, count) || ! juce::CharPointer_UTF8::isValidString (data, int (count)))
            return {};
        return juce::String::fromUTF8 (data, int (count));
    }
};
#endif

juce::String fetchRelease()
{
   #if JUCE_WINDOWS
    return Request().get();
   #else
    return {};
   #endif
}

using Version = std::array<int, 3>;

std::optional<Version> parse (const juce::String& text)
{
    if (text.length() > 20 || ! text.containsOnly ("0123456789.")) return {};
    const auto parts = juce::StringArray::fromTokens (text, ".", "");
    if (parts.size() != 3) return {};
    Version version {};
    for (int i = 0; i < 3; ++i)
    {
        if (parts[i].length() > 6) return {};
        version[size_t (i)] = parts[i].getIntValue();
        if (juce::String (version[size_t (i)]) != parts[i]) return {};
    }
    return version;
}

juce::File preferencesFile()
{
    juce::PropertiesFile::Options options;
    options.applicationName = JucePlugin_Name;
    options.folderName = "Red Rook";
    options.osxLibrarySubFolder = "Application Support/Red Rook";
    options.filenameSuffix = ".updates";
    return options.getDefaultFile();
}

struct Preference
{
    juce::int64 attempt = 0;
    juce::String latest;

    juce::String text() const
    {
        return "weekly " + juce::String (attempt) + " " + (latest.isEmpty() ? "-" : latest);
    }
};

std::optional<Preference> read (const juce::File& file)
{
    if (file == juce::File() || file.isSymbolicLink() || ! file.existsAsFile()) return {};
    juce::FileInputStream stream (file);
    char buffer[65];
    const int size = stream.read (buffer, sizeof buffer);
    if (size <= 0 || size > 64 || ! juce::CharPointer_UTF8::isValidString (buffer, size)) return {};
    const auto text = juce::String::fromUTF8 (buffer, size);
    const auto fields = juce::StringArray::fromTokens (text, " ", "");
    if (fields.size() != 3 || fields[1].length() > 15) return {};
    Preference value { fields[1].getLargeIntValue(), fields[2] == "-" ? juce::String() : fields[2] };
    if (value.attempt < 0 || (value.latest.isNotEmpty() && ! parse (value.latest))
        || value.text() != text || text.getNumBytesAsUTF8() != size_t (size)) return {};
    return value;
}

bool save (const juce::File& file, const juce::String& text)
{
    if (file == juce::File() || file.isSymbolicLink() || ! file.getParentDirectory().createDirectory())
        return false;
    juce::TemporaryFile temp (file);
    return temp.getFile().appendText (text) && temp.getFile().getSize() == juce::int64 (text.getNumBytesAsUTF8())
        && temp.getFile().replaceFileIn (file);
}

struct FileLock
{
    explicit FileLock (const juce::File& file, int timeoutMs = 0)
        : lock ("RookEQ-updates-" + juce::String::toHexString (file.getFullPathName().hashCode64())),
          acquired (lock.enter (timeoutMs)) {}
    ~FileLock() { if (acquired) lock.exit(); }
    juce::InterProcessLock lock;
    const bool acquired;
};
}

UpdateChecker::UpdateChecker() : UpdateChecker (preferencesFile()) {}

UpdateChecker::UpdateChecker (juce::File preferences, Fetch transport)
    : Thread ("Rook EQ update check"), file (std::move (preferences)), fetch (transport ? std::move (transport) : fetchRelease) {}

UpdateChecker::~UpdateChecker()
{
    signalThreadShouldExit();
    waitForThreadToExit (-1);
}

juce::String UpdateChecker::stableVersion (const juce::String& response)
{
    if (response.isEmpty() || response.getNumBytesAsUTF8() > maxBytes) return {};
    const auto text = response.trim();
    if (! text.startsWithChar ('{') || ! text.endsWithChar ('}')) return {};
    int depth = 0;
    bool quoted = false;
    for (auto p = text.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (quoted && c == '\\' && ! p.isEmpty()) ++p;
        else if (c == '"') quoted = ! quoted;
        else if (! quoted)
        {
            if (c == '{' || c == '[') ++depth;
            if (c == '}' || c == ']') --depth;
            if (depth > 32 || (depth == 0 && ! p.isEmpty())) return {};
        }
    }
    if (quoted || depth != 0) return {};
    const auto data = juce::JSON::parse (text);
    if (! data.isObject() || ! data["draft"].isBool() || bool (data["draft"])
        || ! data["prerelease"].isBool() || bool (data["prerelease"])
        || ! data["tag_name"].isString()) return {};
    const auto tag = data["tag_name"].toString();
    if (! tag.startsWithChar ('v') || ! parse (tag.substring (1))) return {};
    return tag.substring (1);
}

bool UpdateChecker::isNewer (const juce::String& release, const juce::String& installed)
{
    const auto a = parse (release), b = parse (installed);
    return a && b && *a > *b;
}

juce::URL UpdateChecker::releasePage()
{
    return juce::URL ("https://github.com/cwagoner78/RookEQ/releases/latest");
}

bool UpdateChecker::weekly() const { return read (file).has_value(); }

bool UpdateChecker::setWeekly (bool enabled)
{
    FileLock lock (file);
    if (! lock.acquired) return false;
    if (enabled && weekly()) return true;
    if (! save (file, enabled ? Preference().text() : juce::String ("off")))
        return false;
    nextPoll = 0;
    if (! enabled)
    {
        newer.clear();
        if (background && pending) signalThreadShouldExit();
    }
    return true;
}

void UpdateChecker::checkNow()
{
    if (! pending) start (false, juce::Time::currentTimeMillis());
}

bool UpdateChecker::claimCheck (bool automatic, juce::int64 now)
{
    claimed = 0;
    FileLock lock (file);
    if (! lock.acquired) return ! automatic;
    auto pref = read (file);
    if (automatic)
    {
        if (! pref)
        {
            if (background) newer.clear();
            return false;
        }
        background = true;
        display (pref->latest);
        if (pref->attempt > now)
        {
            pref->attempt = now;
            save (file, pref->text());
            return false;
        }
        if (pref->attempt > 0 && now - pref->attempt < week) return false;
    }

    if (pref)
    {
        pref->attempt = now;
        if (save (file, pref->text())) claimed = now;
    }
    return ! automatic || claimed != 0;
}

void UpdateChecker::start (bool automatic, juce::int64 now)
{
    if (! claimCheck (automatic, now)) return;
    background = automatic;
    result.clear();
    pending = startThread (Priority::low);
    lastCheckFailed = ! pending;
}

void UpdateChecker::run()
{
    if (threadShouldExit()) return;
    result = stableVersion (fetch());
    if (threadShouldExit() || result.isEmpty() || claimed == 0) return;
    FileLock lock (file, 250);
    if (! lock.acquired || threadShouldExit()) return;
    auto pref = read (file);
    if (! pref || pref->attempt != claimed) return;
    pref->latest = result;
    save (file, pref->text());
}

void UpdateChecker::display (const juce::String& release)
{
    newer = isNewer (release, JucePlugin_VersionString) ? release : juce::String();
}

void UpdateChecker::poll (juce::int64 now)
{
    if (pending)
    {
        if (isThreadRunning()) return;
        pending = false;
        lastCheckFailed = result.isEmpty();
        if (background)
        {
            const auto pref = read (file);
            if (! pref || threadShouldExit()) newer.clear();
            else if (! lastCheckFailed && pref->attempt == claimed) display (result);
        }
        else if (! lastCheckFailed) display (result);
        nextPoll = now + 60000;
        return;
    }
    if (now >= nextPoll || nextPoll - now > 60000)
    {
        nextPoll = now + 60000;
        start (true, now);
    }
}
}
