#pragma once
#include "updraft/legacy/Charset.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/Proxy.h"
#include "updraft/base/Time.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/model/Manifest.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

struct UPDRAFT_LEGACY_EXPORT RunRequest
{
    std::string file;   // the verified private copy
    std::string folder; // a private folder to run it in
    InstallerSpec::Type type = InstallerSpec::Type::Custom;
    std::vector<std::string> args;
    int timeoutSeconds = 3600;
    std::int64_t size = 0;    // of the file, 0 = not said
    bool attended = false;    // start it and return: its window is the point
    std::string applications; // where an application from an archive goes, "" = the system's own folder
    std::string output = {};  // a script's: the file, already there, that gets what it prints; "" = nowhere
    std::optional<InstallerSpec::Signer>
        signer = {};          // of the application in an archive, which signerProblem cannot see
    std::string startIn = {}; // the folder a program starts in, "" = `folder`

    const std::string& start() const { return startIn.empty() ? folder : startIn; }
};

struct UPDRAFT_LEGACY_EXPORT RunResult
{
    // Unknown: it was started, but this system cannot say how it ended. Never a success.
    enum class End
    {
        NotStarted,
        Exited,
        TimedOut,
        Unknown
    };
    End end = End::NotStarted;
    int exitCode = -1;
    std::string error; // why it did not start
};

class Computer;
class Screen;
class SystemAccess;

// An open file, or a connection to a server.
class UPDRAFT_LEGACY_EXPORT Stream
{
public:
    virtual ~Stream() = default;
    virtual std::ptrdiff_t read(char* to,
                                std::size_t max) = 0; // bytes read, 0 at the end, -1 on an error or when nothing comes
    virtual bool write(const char* from, std::size_t count) = 0; // all of it
    virtual bool finish() = 0;                                   // close; true when all that was written is on the disk
};

// Where the work of the moment stands in all of it: the second of five packages, of which it is the part from 45 to 55 percent.
struct UPDRAFT_LEGACY_EXPORT Step
{
    int number = 1, of = 1, from = 0, to = 100;
};

// What the engine needs from the system it runs on.
class UPDRAFT_LEGACY_EXPORT Host
{
public:
    virtual ~Host() = default;

    virtual Computer* computer() { return nullptr; } // null where Updraft packages cannot be installed

    virtual Screen* screen() { return nullptr; } // null where it cannot be shown to anybody else

    virtual const SystemAccess* system() const
    {
        return nullptr;
    } // null where nothing of the system itself can be kept as the fleet says

    virtual std::string program() const { return {}; } // this client's own file, "" = not known

    virtual bool replacesRunning() const
    {
        return true;
    } // a file can be replaced while its program runs (not on Windows 95 to Me)

    virtual Paths paths() const = 0;
    virtual std::string platform() const = 0;    // as in a manifest: "windows9x-x86"
    virtual std::string machineName() const = 0; // hashed, unless report.identify is on

    virtual std::string systemVersion() const { return {}; } // "Windows 4.0.950": told only with report.telemetry

    virtual std::string systemName() const { return systemVersion(); } // for people: "Windows 95 (4.0)"

    static std::string windowsName(int major, int minor, bool nt, const std::string& number)
    {
        static const struct
        {
            bool nt;
            int major, minor;
            const char* name;
        } kNames[] =
        {
            { false, 4, 0, "95" },
            { false, 4, 10, "98" },
            { false, 4, 90, "Me" },
            { true, 5, 0, "2000" },
            { true, 5, 1, "XP" },
            { true, 5, 2, "Server 2003" },
            { true, 6, 0, "Vista" },
            { true, 6, 1, "7" }
        }; // later ones don't say it to a program this old

        for (const auto& n : kNames)
        {
            if (n.nt == nt && n.major == major && n.minor == minor)
            {
                return std::string("Windows ") + n.name + " (" + number + ")";
            }
        }

        return (nt && major < 5 ? "Windows NT " : "Windows ") + number;
    }

    // Only told with report.details. The name and the system's version are added by the engine.
    virtual ComputerDetails details() const { return {}; }

    // Only told with report.disks: each fixed volume with its space. No system this client runs on says how healthy a disk is.
    struct Volume
    {
        std::string shown;
        bool system = false;
        double totalGb = 0, usedGb = 0;
    };

    virtual std::vector<Volume> volumes() const { return {}; }

    // What its window can do for whoever sits there (legacy::Programs): settings for anything else are said to be impossible here.
    virtual bool listsPrograms() const { return false; }

    virtual bool restartsServices() const { return false; }

    // What somebody of the fleet has to say to whoever is here, over all other windows. True: a person closed it. False: nobody did in that time.
    struct Notice
    {
        std::string who, title, text;
        int seconds = 60;
    };

    virtual bool canTell() { return false; } // now: somebody could see it

    virtual bool tellsPeople() const { return false; } // this system can at all

    virtual bool tell(const Notice&) { return false; }

    virtual base::TimePoint now() const { return base::Time::now(); }

    virtual std::int64_t uptimeSeconds() const = 0;       // since the system started
    virtual bool makeFolder(const std::string& path) = 0; // true when it is there afterwards
    // Files are the C library's, unless the system's own is not up to it (Mac OS 9).
    virtual std::unique_ptr<Stream> open(const std::string& path,
                                         bool write); // null when it cannot be opened; writing starts empty

    // The same for writing what only this client may read, where the system can do that: its key and the enrolment code.
    virtual std::unique_ptr<Stream> openPrivate(const std::string& path) { return open(path, true); }

    virtual bool remove(const std::string& path) { return std::remove(path.c_str()) == 0; }

    virtual bool rename(const std::string& from, const std::string& to)
    {
        return std::rename(from.c_str(), to.c_str()) == 0;
    } // `to` does not exist

    // The files right in a folder, no folders and no links; empty when it can't be read.
    struct Listed
    {
        std::string name;
        std::int64_t size = 0, changed = 0;
    }; // `changed`: only to compare

    virtual std::vector<Listed> list(const std::string&) { return {}; }

    // To read a file that somebody else may have put there: null when it is anything but an ordinary file of its own.
    virtual std::unique_ptr<Stream> openLog(const std::string& path) { return open(path, false); }

    virtual std::string realPath(const std::string& folder) const { return folder; } // the same for all ways to name it

    // A plain connection to a server, given by name or IPv4 address. Whoever waits for the other end waits at most kPatience
    // seconds. Null with *why when there is none.
    static constexpr int kPatience = 30;
    virtual std::unique_ptr<Stream> connect(const std::string& server, int port, std::string* why);

    // The proxy the system's own programs use.
    virtual ProxySettings proxies() const { return {}; }

    // A system that fetches web addresses itself, proxies and all, and speaks https. Where it cannot, legacy::Download does, over connect().
    virtual bool secure() const { return false; }

    struct Answer
    {
        std::int64_t length = -1; // -1: not said
        std::string elsewhere;    // null was returned, and this is where the server says the file is
    };

    // What it answered with 200. `proxy`: the owner's own, else the system's.
    virtual std::unique_ptr<Stream> fetch(const Address& file, const std::optional<Proxy>& proxy, Answer* answer,
                                          std::string* why);

    // This client's own https over a plain connection (libs/legacy/cross/Tls.h): for a system without any, or whose own is too old for the server.
    virtual bool securesItself() const { return false; }

    virtual std::unique_ptr<Stream> secured(std::unique_ptr<Stream> plain, const std::string& server, std::string* why);

    bool speaksHttps() const { return secure() || securesItself(); }

    // "" when this system can run a file with this extension (".exe") as `spec` asks, else why not.
    virtual std::string refusal(const InstallerSpec& spec, const std::string& extension) const = 0;
    virtual RunResult run(const RunRequest& request) = 0;

    // A program that is on this computer already: a health check, an uninstaller. `file` is its full path.
    virtual RunResult runInstalled(const RunRequest&)
    {
        return { RunResult::End::NotStarted, -1, "This system cannot tell how a program ended" };
    }

    virtual bool tellsHowItEnded(const std::string&) const { return false; } // runInstalled works here for that file

    // An application put in place of the one before: going back to an older one needs no uninstaller.
    virtual bool replaces(const std::string&) const { return false; } // by extension

    // Who signed a file: "" = this signer did, and the signature is good. Unknown is never good.
    virtual bool checksSigner(const InstallerSpec::Signer&, const std::string&) const
    {
        return false;
    } // in a file with this extension

    virtual std::string signerProblem(const std::string&, const InstallerSpec::Signer&)
    {
        return "The vendor's signature cannot be checked here";
    }

    virtual Charset::Name charset() const { return Charset::Name::Ascii; } // of the text its window draws

    virtual std::string printed(const std::string& output) const
    {
        return Charset::toUtf8(output, charset());
    } // what a script printed, as UTF-8

    virtual void working(const std::string&) {
    } // "Installing Fonts 2.0": for a window that can say so; "" = still at it

    virtual void step(const Step&) {} // of the work named next

    virtual void progress(int) {} // of that, how much of 100 is done; until it is said, nobody knows

    // While something goes on that must not wait for the network: each of its waits calls goesOn() many times a second, and gives up on false.
    void during(std::function<bool()> what) { m_during = std::move(what); }

    bool goesOn() const { return !m_during || m_during(); }

    void useProxy(std::optional<Proxy> proxy) { m_proxy = std::move(proxy); } // the owner's own

    const std::optional<Proxy>& ownProxy() const { return m_proxy; }

    std::optional<Proxy> proxyFor(const std::string& server) const; // nullopt = straight there

protected:
    virtual bool commit(std::FILE*)
    {
        return true;
    } // the C library's file reaches the disk itself, not only the system's cache
    class CStream;
    std::unique_ptr<Stream> streamOf(std::FILE* file); // of one that was opened to read

private:
    std::optional<Proxy> m_proxy;
    std::function<bool()> m_during;
};

} // namespace updraft::legacy
