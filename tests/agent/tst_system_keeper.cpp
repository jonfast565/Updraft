// Keeping the operating system as set: what is put back and what is left alone, services and files, and when new settings count as proven.
#include "RootText.h"
#include "Test.h"
#include "Files.h"
#include "Joined.h"
#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/CentralSettings.h"
#include "updraft/agent/SystemParts.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/io/EventLoop.h"
#include "updraft/uds/Files.h"

#include <chrono>
#include <map>

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;
using manage::AtStart;
using manage::Service;
using manage::ServiceOp;
using manage::ServiceState;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;

namespace
{

Json json(const std::string& text)
{
    std::string why;
    const auto o = Json::parse(text, &why);
    REQUIRE_MESSAGE(o, why);
    return *o;
}

std::string read(const std::string& file)
{
    return Fs::readFile(file, 1 << 21).value_or("(none)");
}

// A computer that is a table: a thing's name and its value.
struct Computer
{
    std::map<std::string, std::string> has;
    std::string trouble;                // why a change fails; it does nothing then
    bool blind = false;                 // nothing can be read just now
    bool ignores = false;               // changes seem to work and do nothing
    std::function<void()> beforeChange; // a crash, or somebody looking at the disk
    int changes = 0;
};

class TablePart : public SystemPart
{
public:
    explicit TablePart(Computer& c)
        : m_c(c)
    {}

    static std::string key(const SystemItem& i) { return i.readyMade() ? i.name : i.path + i.service; }

    static std::string value(const SystemItem& i)
    {
        return i.kind == Kind::Service      ? (i.running ? "running" : "off")
               : i.kind == Kind::ScreenLock ? std::to_string(i.minutes)
               : i.readyMade()              ? "on"
                                            : i.text;
    }

    Seen look(const SystemItem& i) override
    {
        if (m_c.blind)
        {
            return { { Is::Unknown, "busy" }, {} };
        }

        const auto it = m_c.has.find(key(i));
        const Json now = it == m_c.has.end() ? Json() : Json(it->second);
        std::int64_t minutes = 0;
        const bool stricter = i.kind == Kind::ScreenLock && Text::toInt64(now.asString(), &minutes) && minutes > 0 &&
                              minutes <= i.minutes;
        return { { stricter || now.asString() == value(i) ? Is::InPlace : Is::Differs, "" }, now };
    }

    Done apply(const SystemItem& i, const Json&) override { return to(key(i), Json(value(i))); }

    Done restore(const SystemItem& i, const Json& before) override { return to(key(i), before); }

private:
    Done to(const std::string& k, const Json& v)
    {
        if (m_c.beforeChange)
        {
            m_c.beforeChange();
        }

        if (!m_c.trouble.empty())
        {
            return { false, m_c.trouble };
        }

        ++m_c.changes;

        if (m_c.ignores)
        {
            return {};
        }

        if (v.isNull())
        {
            m_c.has.erase(k);
        }
        else
        {
            m_c.has[k] = v.asString();
        }

        return {};
    }

    Computer& m_c;
};

struct Bench
{
    test::TempDir dir;
    Computer c;
    std::int64_t now = 1'000'000;
    std::set<Kind> locked;
    std::vector<std::string> said; // of the last pass

    std::string folder; // below dir

    std::string file() const { return dir.path() + folder + SystemRecordFile::kName; }

    SystemKeeper keeper()
    {
        const auto part = std::make_shared<TablePart>(c);
        SystemKeeper::Parts parts;

        for (const Kind k : { Kind::Firewall, Kind::ScreenLock, Kind::Service, Kind::File })
        {
            parts[k] = part;
        }

        return { SystemRecordFile::at(file()), parts, "linux" };
    }

    std::map<std::string, SystemState> pass(const std::string& system, bool onTrial = false)
    {
        std::string why;
        const auto items = SystemItems::parse(json(system), &why);
        REQUIRE_MESSAGE(items, why);
        const auto out = keeper().pass({ *items, locked, onTrial }, now += 1800);
        said.clear();

        for (const auto& x : out.changes)
        {
            said.push_back(x.id + " " + x.what + (x.why.empty() ? "" : " " + x.why));
        }

        return out.states;
    }

    std::string is(const std::map<std::string, SystemState>& all, const std::string& id) const
    {
        const auto it = all.find(id);
        return it == all.end() ? "(nothing)" : SystemState::word(it->second.is);
    }

    std::string changes() const { return Text::join(said, "; "); }
};

std::string motd(const std::string& text, const std::string& path = "/etc/motd", const std::string& name = "motd",
                 const std::string& apply = "keep")
{
    return R"({"apply":")" + apply + R"(","files":{")" + name + R"(":{"system":"linux","path":")" + path +
           R"(","text":")" + text + R"("}}})";
}

const std::string kNothing = R"({"apply":"keep"})", kOff = R"({"apply":"off"})";

struct FakeMachine : manage::Machine
{
    std::vector<Service>& all;
    std::vector<std::string>& told;
    std::string& trouble;

    FakeMachine(std::vector<Service>& a, std::vector<std::string>& t, std::string& w)
        : all(a),
          told(t),
          trouble(w)
    {}

    Found<Service> services() override { return { "", all }; }

    Found<manage::Process> processes() override { return {}; }

    Found<std::string> sources() override { return {}; }

    std::string end(std::uint64_t, std::uint64_t, bool) override { return {}; }

    std::string log(const manage::LogFilter&, const Sink&) override { return {}; }

    std::string act(ServiceOp op, const std::string& name) override
    {
        static const char* const words[] = { "start", "stop", "restart", "enable", "disable" };
        told.push_back(std::string(words[int(op)]) + " " + name);

        if (!trouble.empty())
        {
            return trouble;
        }

        for (Service& s : all)
        {
            if (s.name == name)
            {
                if (op == ServiceOp::Enable || op == ServiceOp::Disable)
                {
                    s.atStart = op == ServiceOp::Enable ? AtStart::On : AtStart::Off;
                }
                else
                {
                    s.state = op == ServiceOp::Stop ? ServiceState::Stopped : ServiceState::Running;
                }
            }
        }

        return {};
    }
};

struct Rack
{
    std::vector<Service> all
    {
        {
            "nginx.service",
            "",
            ServiceState::Running,
            AtStart::On,
            0,
            ""
        },
        {
            "cups.service",
            "",
            ServiceState::Stopped,
            AtStart::Off,
            0,
            ""
        },
        {
            "dbus.service",
            "",
            ServiceState::Running,
            AtStart::Fixed,
            0,
            "system-service"
        }
    };
    std::vector<std::string> told;
    std::string trouble;

    std::shared_ptr<SystemServices> services()
    {
        return std::make_shared<SystemServices>(std::make_unique<FakeMachine>(all, told, trouble));
    }
};

// The usual scratch folders have our name, and what has our name is left alone.
const std::string kPlain = Fs::utf8(std::filesystem::temp_directory_path()) + "/keeper-XXXXXX";

SystemItem service(const std::string& name, bool running)
{
    SystemItem i;
    i.kind = Kind::Service;
    i.name = "x";
    i.service = name;
    i.running = running;
    return i;
}

// Answers the fleet server's address when the test says so, and nothing else at all.
class SlowServer : public io::HttpClient
{
public:
    struct Call : io::HttpCall
    {
        void abort() override {}

        std::size_t available() const override { return 0; }

        std::string read(std::size_t) override { return {}; }

        bool timedOut() const override { return false; }
    };

    std::vector<io::HttpRequest> asked;
    std::vector<Handlers> open;

    std::shared_ptr<io::HttpCall> send(io::HttpRequest r, Handlers h) override
    {
        if (Text::contains(r.url, "/v1/report"))
        {
            asked.push_back(std::move(r));
            open.push_back(std::move(h));
        }

        return std::make_shared<Call>();
    }

    void answer()
    {
        const Handlers h = open.back();
        h.onResponse({ 200, {}, {} });
        h.onData("{}");
        h.onDone(nullptr);
    }
};

} // namespace

class TstSystemKeeper
{
public:
    void itIsSetAndPutBack()
    {
        Bench b;
        b.c.has["/etc/motd"] = "old";
        UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("in-place"));
        UPDRAFT_COMPARE(b.changes(), std::string("file:motd set"));
        b.pass(motd("new"));
        REQUIRE((b.said.empty() && b.c.changes == 1));
        b.c.has["/etc/motd"] = "by hand";
        b.pass(motd("new"));
        UPDRAFT_COMPARE(b.changes(), std::string("file:motd put-back"));
        b.pass(motd("newer"));
        UPDRAFT_COMPARE(b.changes(), std::string("file:motd set"));
        b.pass(kNothing); // and the value from before all of this comes back
        UPDRAFT_COMPARE(b.changes(), std::string("file:motd taken-back"));
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("old"));
        b.pass(motd("new", "/etc/new"));
        b.pass(kNothing);
        REQUIRE(!b.c.has.contains("/etc/new")); // which was that there was none
    }

    void whatSomebodyElseMadeOfItStays()
    {
        Bench b;
        b.c.has["/etc/motd"] = "old";
        b.pass(motd("new"));
        b.c.has["/etc/motd"] = "by hand";
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("by hand"));
        REQUIRE(b.said.empty());
        // it was as wished before anybody asked: nothing was changed, so nothing is taken back
        b.pass(motd("by hand"));
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("by hand"));
    }

    void watchingAndOffChangeNothing()
    {
        Bench b;
        UPDRAFT_COMPARE(b.is(b.pass(motd("new", "/etc/motd", "motd", "watch")), "file:motd"), std::string("differs"));
        REQUIRE((b.c.changes == 0 && !Fs::existsAny(b.file())));
        b.pass(motd("new"));
        b.pass(R"({"apply":"watch"})");
        REQUIRE(b.pass(kOff).empty());
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("new")); // turning it off changes nothing back
        UPDRAFT_COMPARE(
            b.is(b.pass(R"({"apply":"keep","files":{"x":{"system":"windows","path":"C:\\a\\b","text":""}}})"),
                 "file:x"),
            std::string("(nothing)"));
    }

    void anotherPathOrAnotherName()
    {
        Bench b;
        b.c.has["/a"] = "old a";
        b.pass(motd("new", "/a"));
        b.pass(motd("new", "/b")); // the same name for another file
        REQUIRE((b.c.has["/a"] == "old a" && b.c.has["/b"] == "new"));
        const int changes = b.c.changes;
        b.pass(motd("new", "/b", "other")); // another name for the same file
        UPDRAFT_COMPARE(b.c.changes, changes);
        b.pass(kNothing);
        REQUIRE(!b.c.has.contains("/b"));
    }

    void theServerCannotLoosen()
    {
        Bench b;

        b.c.has =
        {
            {
                "firewall",
                "off"
            },
            {
                "screen_lock",
                "0"
            }
        };

        b.pass(R"({"apply":"keep","firewall":"on","screen_lock":"5"})");
        REQUIRE((b.c.has["firewall"] == "on" && b.c.has["screen_lock"] == "5"));

        for (const char* looser :
        {
            R"({"apply":"keep"})", R"({"apply":"keep","firewall":"leave","screen_lock":"60"})", R"({"apply":"watch"})",
            R"({"apply":"off"})", R"({"apply":"keep"})"
        })
        {
            for (const bool trial : { true, false })
            {
                b.pass(looser, trial);
            }

            REQUIRE_MESSAGE((b.c.has["firewall"] == "on" && b.c.has["screen_lock"] == "5"), looser);
        }

        b.pass(
            R"({"apply":"keep","firewall":"on","give_back":["firewall","screen_lock"]})"); // what is wished for as well isn't given back
        REQUIRE((b.c.has["firewall"] == "on" && b.c.has["screen_lock"] == "0"));
        b.pass(R"({"apply":"keep","give_back":["firewall"]})", true);
        UPDRAFT_COMPARE(b.c.has["firewall"], std::string("on")); // not while the settings are on trial
        b.pass(R"({"apply":"keep","give_back":["firewall"]})");
        UPDRAFT_COMPARE(b.c.has["firewall"], std::string("off"));
        UPDRAFT_COMPARE(b.changes(), std::string("firewall given-back"));
    }

    void theOwnersLockEndsTheKeeping()
    {
        Bench b;
        b.c.has["/etc/motd"] = "old";
        b.pass(motd("new"));
        b.locked = SystemKeeper::locked({ "system.files" });
        REQUIRE((b.locked == std::set<Kind>{ Kind::File } && SystemKeeper::locked({ "system" }).size() == 7));
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("new"));
    }

    void itDoesNotFightForEver()
    {
        Bench b;
        b.pass(motd("new"));

        for (int i = 0; i < SystemRecord::kFights; ++i)
        {
            b.c.has["/etc/motd"] = "by a tool";
            UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("in-place"));
        }

        b.c.has["/etc/motd"] = "by a tool";
        UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("changed-back"));
        UPDRAFT_COMPARE(b.changes(), std::string("file:motd failed changed-back"));
        UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("changed-back"));
        REQUIRE((b.said.empty() && b.c.has["/etc/motd"] == "by a tool"));
        b.now += SystemRecord::kDay;
        UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("in-place"));
    }

    void whatFailsIsSaidAndTriedAgain()
    {
        Bench b;
        b.c.trouble = "disk full";
        auto s = b.pass(motd("new"));
        REQUIRE((s["file:motd"].is == Is::Failed && s["file:motd"].why == "disk full"));
        b.c.trouble.clear();
        UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("failed")); // not every half hour
        b.now += SystemKeeper::kRetry;
        UPDRAFT_COMPARE(b.is(b.pass(motd("new")), "file:motd"), std::string("in-place"));
        b.c.ignores = true; // only what was read back counts
        UPDRAFT_COMPARE(b.is(b.pass(motd("newer")), "file:motd"), std::string("failed"));
        b.c.ignores = false;
        b.pass(kNothing);
        REQUIRE(!b.c.has.contains("/etc/motd"));
    }

    void theValueFromBeforeIsOnTheDiskFirst()
    {
        Bench b;
        b.c.has["/etc/motd"] = "old";
        std::string then;
        b.c.beforeChange = [&]
        {
            then = read(b.file());
            throw 1;
        }; // the power goes

        bool gone = false;

        try
        {
            b.pass(motd("new"));
        }
        catch (int)
        {
            gone = true;
        }

        REQUIRE((gone && Text::contains(then, "\"old\"")));
        b.c.beforeChange = {};
        b.c.has["/etc/motd"] = "new"; // the change was made, and nobody wrote that down
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("old"));

        Bench full; // where nothing can be written nothing is changed
        full.folder = "/a-file";
        REQUIRE(Fs::writeFileAtomic(full.dir.path() + full.folder, "no folder"));
        auto s = full.pass(motd("new"));
        REQUIRE_MESSAGE((s["file:motd"].why == "not-written-down" && full.c.changes == 0), s["file:motd"].why);

        Bench damaged; // nor where the record can't be read
        REQUIRE(Fs::makeDirs(damaged.file()));
        s = damaged.pass(motd("new"));
        REQUIRE_MESSAGE((s["file:motd"].why == "record-damaged" && damaged.c.changes == 0), s["file:motd"].why);
    }

    // An entry gets another path while the file of the old one can't be given back: the two are never mixed up.
    void anotherThingUnderTheSameName()
    {
        Bench b;

        b.c.has =
        {
            {
                "/etc/a",
                "a before"
            },
            {
                "/etc/b",
                "b before"
            }
        };

        b.pass(motd("new", "/etc/a"));
        b.c.trouble = "disk full";
        const auto out = b.pass(motd("new", "/etc/b"));
        REQUIRE((b.is(out, "file:motd") == "failed" && out.at("file:motd").why == "other-first" &&
                 b.c.has["/etc/b"] == "b before"));
        b.c.trouble.clear();
        b.pass(motd("new", "/etc/b"));
        REQUIRE((b.c.has["/etc/a"] == "a before" && b.c.has["/etc/b"] == "new"));
        b.locked = { Kind::File }; // the owner has one of this name for something else
        b.pass(motd("mine", "/etc/a"));
        REQUIRE((b.c.has["/etc/a"] == "mine" && b.c.has["/etc/b"] == "new"));
        b.locked.clear();
        b.pass(kNothing);
        REQUIRE((b.c.has["/etc/a"] == "a before" && b.c.has["/etc/b"] == "new"));
    }

    // Without the record nobody knows what was there before: nothing is changed, and nothing that was put away is thrown away.
    void aDamagedRecordStopsEverything()
    {
        Bench b;
        b.c.has["/etc/motd"] = "old";
        b.pass(motd("new"));
        const std::string good = read(b.file());

        for (const std::string& bad :
             { std::string("{"), good.substr(0, good.size() / 2), std::string(R"({"entries":{"file:motd":5}})") })
        {
            REQUIRE(Fs::writeFileAtomic(b.file(), bad));
            const int changes = b.c.changes;
            const auto out = b.pass(motd("newer"));
            REQUIRE((b.is(out, "file:motd") == "unknown" && b.c.changes == changes && read(b.file()) == bad));
            REQUIRE((SystemKeeper::confirm(SystemRecordFile::at(b.file())) &&
                     read(b.file()) == bad)); // other settings can still be proven
        }

        REQUIRE(Fs::writeFileAtomic(b.file(), good));
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("old"));
    }

    // What failed is undone as soon as it can be read, and not forgotten because it couldn't.
    void anUnreadableOneIsUndoneLater()
    {
        Bench b;
        b.c.has["/etc/motd"] = "old";
        b.pass(motd("new"), true);
        b.c.blind = true;
        b.pass(kNothing);
        b.c.blind = false;
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("new"));
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["/etc/motd"], std::string("old"));
    }

    void settingsThatFailTheirTrialAreUndone()
    {
        const std::string first =
            R"({"apply":"keep","screen_lock":"10","files":{"motd":{"system":"linux","path":"/etc/motd","text":"one"}}})";
        const std::string second =
            R"({"apply":"keep","firewall":"on","screen_lock":"5","files":{"motd":{"system":"linux","path":"/etc/motd","text":"two"}}})";

        for (const std::string& after : { first, kOff })
        {
            Bench b;

            b.c.has =
            {
                {
                    "/etc/motd",
                    "old"
                },
                {
                    "screen_lock",
                    "0"
                },
                {
                    "firewall",
                    "off"
                }
            };

            b.pass(first, true);
            REQUIRE(SystemKeeper::confirm(SystemRecordFile::at(b.file())));
            b.pass(second, true);
            b.pass(second, true); // it started twice
            REQUIRE((b.c.has["firewall"] == "on" && b.c.has["screen_lock"] == "5" && b.c.has["/etc/motd"] == "two"));
            b.pass(after); // the settings from before are back, and nobody confirmed the others
            REQUIRE_MESSAGE(
                (b.c.has["firewall"] == "off" && b.c.has["screen_lock"] == "10" && b.c.has["/etc/motd"] == "one"),
                b.changes());
            b.pass(kNothing);
            REQUIRE((b.c.has["/etc/motd"] == "old" && b.c.has["screen_lock"] == "10"));
        }

        Bench b; // confirmed: a later one can't be passed off as a failure
        b.c.has["firewall"] = "off";
        b.pass(second, true);
        REQUIRE(SystemKeeper::confirm(SystemRecordFile::at(b.file())));
        b.pass(kNothing);
        UPDRAFT_COMPARE(b.c.has["firewall"], std::string("on"));
    }

    void servicesAsTheyAreToBe()
    {
        Rack r;
        ServicePart p(r.services());
        const auto is = [&](const std::string& name, bool running)
        {
            return std::string(SystemState::word(p.look(service(name, running)).state.is));
        };

        REQUIRE((is("nginx", true) == "in-place" && is("nginx.service", false) == "differs" &&
                 is("cups", false) == "in-place" && is("dbus", false) == "impossible"));
        REQUIRE((is("none", false) == "in-place" && is("none", true) == "impossible"));
        const Json before = p.look(service("nginx", false)).now;
        REQUIRE(p.apply(service("nginx", false), before).ok);
        UPDRAFT_COMPARE(Text::join(r.told, "; "), std::string("disable nginx.service; stop nginx.service"));
        UPDRAFT_COMPARE(is("nginx", false), std::string("in-place"));
        r.told.clear();
        REQUIRE(p.restore(service("nginx", false), before).ok);
        UPDRAFT_COMPARE(Text::join(r.told, "; "), std::string("enable nginx.service; start nginx.service"));
        r.all[0].state = ServiceState::Busy;
        ServicePart later(r.services());
        UPDRAFT_COMPARE(std::string(SystemState::word(later.look(service("nginx", true)).state.is)),
                        std::string("unknown"));
    }

    void filesAsTheyAreToBe()
    {
        test::TempDir dir(kPlain);
        Rack r;
        const std::string root = Fs::utf8(std::filesystem::weakly_canonical(Fs::path(dir.path()))),
                          store = root + "/kept", path = root + "/etc/app.conf";
        const auto part = [&]
        {
            return FilePart(store, { root + "/own", root + "/agent.json" }, r.services());
        };

        SystemItem i;
        i.kind = Kind::File;
        i.path = path;
        i.text = "new\n";
        i.service = "nginx";
        FilePart p = part();
        REQUIRE((p.look(i).state.is == Is::Differs && p.look(i).now.isNull()));
        REQUIRE(p.apply(i, Json()).ok); // with its folder
        REQUIRE((read(path) == "new\n" && r.told.back() == "restart nginx.service"));
        REQUIRE(p.restore(i, Json()).ok);
        REQUIRE(!Fs::existsAny(path));

        REQUIRE(Fs::writeFileAtomic(path, "old", Fs::Access::Private));
        const Json before = p.look(i).now;
        REQUIRE((p.keep(i, before).ok && p.apply(i, before).ok));
#ifndef _WIN32
        UPDRAFT_COMPARE(uds::Files::modeOf(path), 0600); // it keeps its rights
        i.readers = SystemItem::Readers::Everyone;
        REQUIRE(p.look(i).state.is == Is::Differs);
        const auto restarts = r.told.size();
        REQUIRE((p.apply(i, p.look(i).now).ok && r.told.size() == restarts)); // nothing in it changed
        UPDRAFT_COMPARE(uds::Files::modeOf(path), 0644);
        i.readers = SystemItem::Readers::Admins;
        REQUIRE(
            (p.apply(i, p.look(i).now).ok && uds::Files::modeOf(path) == 0600 && p.look(i).state.is == Is::InPlace));
#endif
        p.tidy({ before });
        REQUIRE((p.restore(i, before).ok && read(path) == "old"));
        p.tidy({});
        REQUIRE(!p.restore(i, before).ok); // it was thrown away: then ours stays
        UPDRAFT_COMPARE(read(path), std::string("old"));

        r.trouble = "did-not-stay"; // the service doesn't like the file
        REQUIRE(p.keep(i, before).ok);
        const auto done = p.apply(i, before);
        REQUIRE((!done.ok && done.why == "restart: did-not-stay" && read(path) == "old"));
    }

    void filesThatStayAsTheyAre()
    {
        test::TempDir dir(kPlain);
        Rack r;
        const std::string root = Fs::utf8(std::filesystem::weakly_canonical(Fs::path(dir.path())));
        FilePart p(root + "/kept", { root + "/own", root + "/agent.json" }, r.services());
        const auto why = [&](const std::string& path)
        {
            SystemItem i;
            i.kind = Kind::File;
            i.path = root + path;
            const auto s = p.look(i).state;
            return std::string(SystemState::word(s.is)) + " " + s.why;
        };

        REQUIRE((Fs::makeDirs(root + "/own") && Fs::makeDirs(root + "/folder")));

        for (const char* own :
        {
            "/own/settings.json", "/agent.json", "/updraftd.service", "/Updraft/trust.json", "/com.updraft.agent.plist"
        })
        {
            UPDRAFT_COMPARE(why(own), std::string("impossible own-file"));
        }

        UPDRAFT_COMPARE(why("/folder"), std::string("impossible no-file"));
        REQUIRE(Fs::writeFileAtomic(root + "/large", std::string(FilePart::kMost + 1, 'x')));
        UPDRAFT_COMPARE(why("/large"), std::string("impossible too-large"));
#ifndef _WIN32
        std::filesystem::create_symlink(root + "/large", root + "/link");
        std::filesystem::create_directory_symlink(root + "/own", root + "/way");
        UPDRAFT_COMPARE(why("/link"), std::string("impossible a-link"));
        UPDRAFT_COMPARE(why("/way/settings.json"), std::string("impossible own-file")); // by its real place
#endif
    }

    // Only the answer to a report that was sent after the system was changed says that the server can still be reached.
    void whatProvesNewSettings()
    {
        test::TempDir dir;
        const std::string state = dir.path() + "/state", config = dir.path() + "/agent.json";
        const std::string machine = MachineKey::idFor(Trust::rootKeyIn(UPDRAFT_TEST_ROOT), "desk");
        test::Joined::in(state, machine, base::Crypto::generateKeyPair());
        const Json own =
            json(
                R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT
                R"(","source":{"kind":"https","url":"https://none.example/"},"products":[],"report":{"url":"https://fleet.example/v1/report"}})")
                .set("state_dir", state)
                .set("machine_id", "desk");
        REQUIRE(Fs::writeFileAtomic(config, own.dump(), Fs::Access::Private));
        SettingsKeeper k;
        REQUIRE(k.offer(
            {
                SettingsSchema::Part::Protected,
                1,
                machine,
                {},
                json(
                    R"({"system":{"apply":"keep","files":{"motd":{"system":"linux","path":"/etc/motd","text":"new"}}}})")
            }));
        REQUIRE(Fs::writeFileAtomic(state + CentralSettings::kFile, k.dump(), Fs::Access::Private));
        std::string why;
        const auto c = CentralSettings::load(config, &why, [](const std::string&, const std::string&) {});
        REQUIRE_MESSAGE((c && c->systemItems.apply == SystemItems::Apply::Keep), why);

        io::EventLoop loop;
        SlowServer http;
        Computer computer;
        std::atomic<bool> go{ false };
        AgentEngine engine(*c, AgentIo
        {
            http,
            loop,
            {}
        });
        engine.setSettingsInterval(
            std::chrono::milliseconds(400)); // which asks the server as long as the settings are on trial
        engine.setSystemKeeper(
            [&](const auto& cancelled)
            {
                while (!go && !cancelled())
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }

                return SystemKeeper(SystemRecordFile::at(state + SystemRecordFile::kName),
                                    { { Kind::File, std::make_shared<TablePart>(computer) } }, "linux", "", cancelled);
            });
        const auto run = [&](const std::function<bool()>& until)
        {
            for (int i = 0; i < 500 && !until(); ++i)
            {
                loop.after(std::chrono::milliseconds(10),
                           [&]
                           {
                               loop.stop();
                           });
                loop.run();
            }

            return until();
        };

        const auto onTrial = [&]
        {
            return SettingsKeeper::parse(read(state + CentralSettings::kFile)).onTrial();
        };

        const auto toUndo = [&]
        {
            return !SystemRecord::parse(read(state + SystemRecordFile::kName)).find("file:motd")->trial.isNull();
        };

        REQUIRE(engine.start(&why));
        REQUIRE(run(
            [&]
            {
                return http.asked.size() == 1;
            }));
        REQUIRE(http.asked[0].newConnection);
        go = true;
        REQUIRE(run(
            [&]
            {
                return computer.has["/etc/motd"] == "new" &&
                       Text::contains(read(state + SystemRecordFile::kName), "in-place");
            }));
        run(
            [n = 0]() mutable
            {
                return ++n > 10;
            });        // the pass is over
        http.answer(); // to the one from before
        REQUIRE((onTrial() && toUndo()));
        REQUIRE(run(
            [&]
            {
                return http.asked.size() == 2;
            }));                                    // asked at once
        const Json sent = json(http.asked[1].body); // and told how it stands, without what is in the file
        const auto it = std::find_if(sent["reports"].array().begin(), sent["reports"].array().end(),
                                     [](const Json& r)
                                     {
                                         return r["type"].asString() == "system";
                                     });
        REQUIRE(it != sent["reports"].array().end());
        UPDRAFT_COMPARE((*it)["report"]["states"].dump(), std::string(R"({"file:motd":{"state":"in-place"}})"));
        REQUIRE(!Text::contains(it->dump(), "/etc/motd"));
        REQUIRE(engine.systemStates().at("file:motd").is == Is::InPlace);
        http.answer();
        REQUIRE((!onTrial() && !toUndo()));
    }
};

UPDRAFT_CASE(TstSystemKeeper, itIsSetAndPutBack)
UPDRAFT_CASE(TstSystemKeeper, whatSomebodyElseMadeOfItStays)
UPDRAFT_CASE(TstSystemKeeper, watchingAndOffChangeNothing)
UPDRAFT_CASE(TstSystemKeeper, anotherPathOrAnotherName)
UPDRAFT_CASE(TstSystemKeeper, theServerCannotLoosen)
UPDRAFT_CASE(TstSystemKeeper, theOwnersLockEndsTheKeeping)
UPDRAFT_CASE(TstSystemKeeper, itDoesNotFightForEver)
UPDRAFT_CASE(TstSystemKeeper, whatFailsIsSaidAndTriedAgain)
UPDRAFT_CASE(TstSystemKeeper, theValueFromBeforeIsOnTheDiskFirst)
UPDRAFT_CASE(TstSystemKeeper, anotherThingUnderTheSameName)
UPDRAFT_CASE(TstSystemKeeper, aDamagedRecordStopsEverything)
UPDRAFT_CASE(TstSystemKeeper, anUnreadableOneIsUndoneLater)
UPDRAFT_CASE(TstSystemKeeper, settingsThatFailTheirTrialAreUndone)
UPDRAFT_CASE(TstSystemKeeper, servicesAsTheyAreToBe)
UPDRAFT_CASE(TstSystemKeeper, filesAsTheyAreToBe)
UPDRAFT_CASE(TstSystemKeeper, filesThatStayAsTheyAre)
UPDRAFT_CASE(TstSystemKeeper, whatProvesNewSettings)
