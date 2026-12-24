#pragma once
#include "updraft/lite/Charset.h"
#include "updraft/lite/Export.h"
#include "updraft/lite/Paths.h"
#include "updraft/base/Time.h"
#include "updraft/model/Manifest.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace updraft::lite {

struct UPDRAFT_LITE_EXPORT RunRequest {
    std::string file;                  // the verified private copy
    std::string folder;                // a private folder to run it in
    InstallerSpec::Type type = InstallerSpec::Type::Custom;
    std::vector<std::string> args;
    int timeoutSeconds = 3600;
    bool attended = false;             // start it and return: its window is the point
    std::string applications;          // where an application from an archive goes, "" = the system's own folder
    std::string output = {};           // a script's: the file, already there, that gets what it prints; "" = nowhere
};

struct UPDRAFT_LITE_EXPORT RunResult {
    // Unknown: it was started, but this system cannot say how it ended. Never a success.
    enum class End { NotStarted, Exited, TimedOut, Unknown };
    End end = End::NotStarted;
    int exitCode = -1;
    std::string error;                 // why it did not start
};

// An open file, or a connection to a server.
class UPDRAFT_LITE_EXPORT Stream {
public:
    virtual ~Stream() = default;
    virtual std::ptrdiff_t read(char *to, std::size_t max) = 0;     // bytes read, 0 at the end, -1 on an error or when nothing comes
    virtual bool write(const char *from, std::size_t count) = 0;    // all of it
    virtual bool finish() = 0;                                      // close; true when all that was written is on the disk
};

// What the engine needs from the system it runs on.
class UPDRAFT_LITE_EXPORT Host {
public:
    virtual ~Host() = default;
    virtual Paths paths() const = 0;
    virtual std::string platform() const = 0;                 // as in a manifest: "windows9x-x86"
    virtual std::string machineName() const = 0;              // only ever used hashed
    virtual std::string systemVersion() const { return {}; }  // "Windows 4.0.950": told only with report.telemetry
    virtual base::TimePoint now() const { return base::Time::now(); }
    virtual std::int64_t uptimeSeconds() const = 0;           // since the system started
    virtual bool makeFolder(const std::string &path) = 0;     // true when it is there afterwards
    // Files are the C library's, unless the system's own is not up to it (Mac OS 9).
    virtual std::unique_ptr<Stream> open(const std::string &path, bool write);   // null when it cannot be opened; writing starts empty
    // The same for writing what only this client may read, where the system can do that: its key and the enrolment code.
    virtual std::unique_ptr<Stream> openPrivate(const std::string &path) { return open(path, true); }
    virtual bool remove(const std::string &path) { return std::remove(path.c_str()) == 0; }
    virtual bool rename(const std::string &from, const std::string &to) { return std::rename(from.c_str(), to.c_str()) == 0; }   // `to` does not exist
    // The files right in a folder, no folders and no links; empty when it can't be read.
    struct Listed { std::string name; std::int64_t size = 0, changed = 0; };   // `changed`: only to compare
    virtual std::vector<Listed> list(const std::string &) { return {}; }
    // To read a file that somebody else may have put there: null when it is anything but an ordinary file of its own.
    virtual std::unique_ptr<Stream> openLog(const std::string &path) { return open(path, false); }
    virtual std::string realPath(const std::string &folder) const { return folder; }   // the same for all ways to name it
    // A plain connection to a server, given by name or IPv4 address. Whoever waits for the other end waits at most kPatience
    // seconds. Null with *why when there is none.
    static constexpr int kPatience = 30;
    virtual std::unique_ptr<Stream> connect(const std::string &server, int port, std::string *why);
    // "" when this system can run a file with this extension (".exe") as `spec` asks, else why not.
    virtual std::string refusal(const InstallerSpec &spec, const std::string &extension) const = 0;
    virtual RunResult run(const RunRequest &request) = 0;
    virtual Charset::Name charset() const { return Charset::Name::Ascii; }   // of the text its window draws
    virtual std::string printed(const std::string &output) const { return Charset::toUtf8(output, charset()); }   // what a script printed, as UTF-8
    virtual void working(const std::string &) {}              // "Installing Fonts 2.0": for a window that can say so

protected:
    virtual bool commit(std::FILE *) { return true; }         // the C library's file reaches the disk itself, not only the system's cache
    class CStream;
    std::unique_ptr<Stream> streamOf(std::FILE *file);           // of one that was opened to read
};

} // namespace updraft::lite
