#include "RotationCommand.h"
#include "Fleet.h"
#include "FleetProfile.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/rotation/KeyRotation.h"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>

using namespace updraft;
using base::Json;
using keys::KeyBackup;
using keys::KeyRing;
using keys::RecoveryCode;
using rotation::KeyRotation;
using rotation::RotationRecord;
using rotation::Stage;
using rotation::Status;

namespace {

constexpr int kOk = 0, kFail = 1, kUsage = 2, kWaiting = 3;

int fail(const std::string &why) { std::cerr << "error: " << why << "\n"; return kFail; }

class Rotation {
public:
    explicit Rotation(const base::CommandLine &p) : m_p(p), m_file(RotationRecord::systemFile()) {}

    int setUp()
    {
        const auto to = destination(m_p.value("to"));
        if (!to) return usage("--to is needed: dir:PATH or github:OWNER/REPO");
        const std::string silent = m_p.value("silent-machines"), server = m_p.value("server");
        if (server.empty()) return usage("--server is needed");
        if (!m_p.isSet("backup")) return usage("--backup is needed: a file for the encrypted copy of your keys");
        if (silent != "yes" && silent != "no") return usage("--silent-machines yes or no is needed: do any machines never report to the fleet server?");
        std::string why;
        const std::string code = RecoveryCode::make();
        std::cerr << "Your recovery code. Write it down; it is not shown again:\n\n    " << code << "\n\n";
        const auto typed = base::SecretPrompt::read("Type it again", &why);
        if (!typed) return fail(why);
        if (RecoveryCode::read(*typed) != code) return fail("that is not the code; nothing was changed");
        why = rotation(*to).setUp({server, *to, RecoveryCode::publicKey(code), base::Fs::absolutePath(m_p.value("backup")), m_p.values("repo"), silent == "yes"});
        if (!why.empty()) return fail(why);
        std::cout << "set up. Run `updraftctl key rotation run` once a day, or keep the fleet console open\n";
        return kOk;
    }

    int look(bool act)
    {
        std::string why;
        const auto rec = RotationRecord::read(m_file, &why);
        if (!rec) return fail(why);
        const auto answer = rec->server.empty() ? std::nullopt : FleetCommand::call(rec->server, FleetCommand::tokenFor(rec->server, m_p.value("token")), "GET", "/admin/machines", {}, &why);
        if (!answer && rec->on) std::cerr << "warning: " << why << "\n";
        const auto fleet = answer ? std::optional(KeyRotation::Fleet{rec->server, (*answer)["machines"]}) : std::nullopt;
        KeyRotation r = rotation(rec->destination);
        const Status s = act ? r.advance(fleet) : r.look(fleet);
        const auto after = RotationRecord::read(m_file, &why);
        return m_p.isSet("json") ? json(s) : text(s, after ? *after : *rec);
    }

    int change(const std::function<std::string(KeyRotation &)> &f, const char *done)
    {
        KeyRotation r = rotation({});
        if (const std::string why = f(r); !why.empty()) return fail(why);
        std::cout << done << "\n";
        return kOk;
    }

private:
    int usage(const std::string &why) const { std::cerr << "error: " << why << "\n"; return kUsage; }

    static std::optional<publish::Destination> destination(const std::string &text)
    {
        publish::Destination d;
        if (text.starts_with("dir:")) { d.kind = publish::Destination::Kind::Folder; d.folder = base::Fs::absolutePath(text.substr(4)); }
        else if (text.starts_with("github:")) { d.kind = publish::Destination::Kind::GitHub; d.repo = text.substr(7); }
        return d.kind != publish::Destination::Kind::None && d.problem().empty() ? std::optional(d) : std::nullopt;
    }

    KeyRotation rotation(const publish::Destination &to) const
    {
        const char *given = std::getenv("GITHUB_TOKEN");
        const bool github = to.kind == publish::Destination::Kind::GitHub;
        return KeyRotation({KeyRing::shared(), m_file, !github ? std::string() : given ? std::string(given) : KeyRing::shared().githubToken(to.api)});
    }

    static const char *name(Stage s)
    {
        static const std::map<Stage, const char *> names = {{Stage::Off, "off"}, {Stage::Idle, "idle"}, {Stage::Introducing, "introducing"}, {Stage::Confirming, "confirming"}, {Stage::Stuck, "stuck"}};
        return names.at(s);
    }

    static int code(const Status &s) { return !s.problem.empty() ? kFail : s.holdups.empty() ? kOk : kWaiting; }

    static int json(const Status &s)
    {
        Json waits = Json::Array{}, done = Json::Array(s.done.begin(), s.done.end());
        for (const auto &h : s.holdups) waits.push(Json().set("id", h.id).set("name", h.name).set("why", h.why));
        std::cout << Json().set("stage", name(s.stage)).set("problem", s.problem).set("since", s.since).set("days_left", s.daysLeft).set("waits_for", waits).set("done", done).dump(4) << "\n";
        return code(s);
    }

    static int text(const Status &s, const RotationRecord &rec)
    {
        for (const std::string &d : s.done) std::cout << d << "\n";
        if (s.stage == Stage::Off) std::cout << "not set up on this computer\n";
        if (s.stage == Stage::Idle) std::cout << "one key is in use; the next change is due in " << s.daysLeft << " days\n";
        if (s.stage == Stage::Introducing) std::cout << "two keys are in use: machines are learning the new one, the old one signs\n";
        if (s.stage == Stage::Confirming) std::cout << "two keys are in use: the new one signs, the old one is still good\n";
        if (s.stage == Stage::Idle && !rec.current.empty()) std::cout << "new installers and agent.json files should carry: " << rec.current << "\n";
        for (const auto &h : s.holdups) std::cout << "  waits for " << h.name << " [" << h.id << "]: " << h.why << "\n";
        if (!s.problem.empty()) std::cerr << "error: " << s.problem << "\n";
        return code(s);
    }

    const base::CommandLine &m_p;
    std::string m_file;
};

int restore(const std::string &file)
{
    std::string why;
    KeyRing &ring = KeyRing::shared();
    if (!ring.lasting()) return fail("this computer has no secret store");
    const auto code = base::SecretPrompt::read("Recovery code", &why);
    const auto entries = code ? KeyBackup::open(file, *code, &why) : std::nullopt;
    const auto added = entries ? ring.restore(*entries, &why) : std::nullopt;
    if (!added) return fail(why);
    std::cout << "restored " << *added << " key(s)\n";
    return kOk;
}

} // namespace

bool RotationCommand::handles(const std::vector<std::string> &args) { return !args.empty() && (args[0] == "rotation" || args[0] == "restore"); }

int RotationCommand::run(const std::vector<std::string> &args)
{
    base::CommandLine p("updraftctl key", "Replace the signing key, with two in use until every machine has switched");
    p.add({"server", "url", "setup: the fleet server your machines report to", ""})
        .add({"token", "token", "Admin token (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)", ""})
        .add({"to", "place", "setup: where policies are published, dir:PATH or github:OWNER/REPO", ""})
        .add({"repo", "owner/name", "setup: a GitHub repository with releases (repeatable)", "", {}, true})
        .add({"backup", "file", "setup: where the encrypted copy of your keys goes", ""})
        .add({"silent-machines", "yes|no", "setup: whether some machines never report to the fleet server", ""})
        .add({"skip", "id", "go-on: a machine, or what else is waited for, not to wait for (repeatable)", "", {}, true})
        .add({"json", "", "status, run: machine-readable output", ""})
        .positionals(1, 2, "rotation setup|status|run|now|go-on|off, or restore FILE");
    std::string why;
    if (!p.parse(args, &why)) { std::cerr << "error: " << why << "\n" << p.helpText(); return kUsage; }
    if (p.helpRequested()) { std::cout << p.helpText(); return kOk; }
    const std::string what = p.positional().size() == 2 ? p.positional()[1] : std::string();
    if (p.positional()[0] == "restore" && !what.empty()) return restore(what);
    if (what == "setup") FleetProfile::fill(&p);
    Rotation r(p);
    const std::map<std::string, std::function<int()>> verbs = {
        {"setup", [&] { return r.setUp(); }},
        {"status", [&] { return r.look(false); }},
        {"run", [&] { return r.look(true); }},
        {"now", [&] { return r.change([](KeyRotation &k) { return k.startNow(); }, "the change starts with the next `updraftctl key rotation run`, or in the console"); }},
        {"off", [&] { return r.change([](KeyRotation &k) { return k.turnOff(); }, "off"); }},
        {"go-on", [&] { return r.change([&](KeyRotation &k) { return p.values("skip").empty() ? std::string("name with --skip what not to wait for") : k.excuse(p.values("skip")); }, "it goes on without them; they may need their agent installed again"); }},
    };
    const auto verb = verbs.find(what);
    if (verb != verbs.end() && p.positional()[0] == "rotation") return verb->second();
    std::cerr << p.helpText();
    return kUsage;
}
