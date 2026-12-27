// The accounts of a machine: the report as rules and the server read it, a fake Linux with its sudo rules, what macOS' tools print, and a
// signed change with everything that must be refused. Nothing here touches an account of this computer; `thisMachine` only reads.
#include "updraft/agent/AccountKeeper.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Test.h"
#include "TestLoop.h"

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;
using Is = AccountReport::Is;
using Fixed = AccountReport::Fixed;
using Op = fleet::AccountChange::Op;
using May = SudoRules::May;
using Outcome = base::Process::Outcome;

namespace
{

Outcome printed(std::string text, int exitCode = 0)
{
    Outcome o;
    o.started = true;
    o.exitCode = exitCode;
    o.output = std::move(text);
    return o;
}

// A Linux of files. Its tools change those files the way the real ones do.
struct Linux
{
    test::TempDir dir;
    std::vector<std::string> ran;
    bool broken = false; // the tools say that all went well and do nothing

    Linux()
    {
        put("/etc/passwd",
            "root:x:0:0:root:/root:/bin/bash\ndaemon:x:1:1::/:/usr/sbin/nologin\nanna:x:1000:1000:Anna:/home/anna:/bin/bash\nbob:x:1001:1001::/home/bob:/bin/bash\n"
            "keys:x:1002:1002::/home/keys:/bin/sh\nnobody:x:65534:65534::/:/usr/sbin/nologin\n");
        put("/etc/shadow",
            "root:!:19000:0:99999:7:::\nanna:$y$a:19000:0:99999:7:::\nbob:$y$b:19000:0:99999:7:::\nkeys:!:19000:0:99999:7:::\n");
        put("/etc/group", "root:x:0:\nsudo:x:27:anna\nusers:x:100:anna,bob\nanna:x:1000:\nbob:x:1001:\nkeys:x:1002:\n");
        put("/etc/sudoers",
            "Defaults env_reset\nroot ALL=(ALL:ALL) ALL\n%sudo   ALL=(ALL:ALL) ALL\n@includedir /etc/sudoers.d\n");
    }

    std::string at(const std::string& path) const { return dir.path() + path; }

    void put(const std::string& path, const std::string& text)
    {
        std::filesystem::create_directories(at(path.substr(0, path.rfind('/'))));
        REQUIRE(Fs::writeFileAtomic(at(path), text));
    }

    std::string text(const std::string& path) const { return Fs::readFile(at(path), 1 << 20).value_or(""); }

    void swap(const std::string& path, const std::string& a, const std::string& b)
    {
        std::string s = text(path);
        const auto i = s.find(a);
        REQUIRE_MESSAGE(i != std::string::npos, a << " in " << s);
        put(path, s.replace(i, a.size(), b));
    }

    Outcome run(const std::string& tool, const std::vector<std::string>& args)
    {
        ran.push_back(tool.substr(tool.rfind('/') + 1) + " " + Text::join(args, " "));

        if (broken)
        {
            return printed("");
        }

        const std::string& who = args.back();

        if (args[0] == "-L")
        {
            swap("/etc/shadow",
                 who + ":$y$" + who[0] + ":19000:0:99999:7:::", who + ":!$y$" + who[0] + ":19000:0:99999:7::1:");
        }

        if (args[0] == "-e" && Text::contains(text("/etc/shadow"), who + ":!$"))
        {
            swap("/etc/shadow", ":7::1:", ":7:::");
        }

        if (args[0] == "-U")
        {
            swap("/etc/shadow", who + ":!", who + ":");
        }

        if (args[0] == "-a")
        {
            swap("/etc/group", "sudo:x:27:anna", "sudo:x:27:anna," + who);
        }

        if (args[0] == "-d")
        {
            std::string who2 = args[1];
            const bool two = Text::contains(text("/etc/group"), "sudo:x:27:anna,bob");
            REQUIRE(two);
            swap("/etc/group", "sudo:x:27:anna,bob", who2 == "anna" ? "sudo:x:27:bob" : "sudo:x:27:anna");
        }

        return printed("");
    }

    LinuxAccounts system(unsigned own = 0)
    {
        return
        {
            dir.path(),
            [this](const std::string& t, const std::vector<std::string>& a)
            {
                return run(t, a);
            },
            own
        };
    }

    AccountReport read(unsigned own = 0) { return system(own).read(); }

    std::string change(Op op, const std::string& name, unsigned own = 0)
    {
        LinuxAccounts s = system(own);
        const auto o = AccountSystem::carryOut(s, { op, name });
        return o.outcome + (o.code.empty() ? "" : " " + o.code);
    }
};

// "anna yes admin" of each
std::string said(const AccountReport& r)
{
    std::string out;

    for (const auto& a : r.accounts)
    {
        out += a.name + " " + AccountReport::isName(a.enabled) + " " + AccountReport::isName(a.admin) +
               (a.fixed == Fixed::System ? " system"
                : a.fixed == Fixed::Own  ? " own"
                                         : "") +
               "; ";
    }

    return out + r.reason;
}

} // namespace

struct TstLocalAccounts
{
    void whatIsSentIsReadBack()
    {
        AccountReport r;
        r.add({ "bob", Is::Yes, Is::No, "never", Fixed::No });
        r.add({ "anna", Is::No, Is::Unknown, "2026-12-01T10:00:00Z", Fixed::Own });
        r.add({ "../x", Is::Yes, Is::Yes, {}, Fixed::No });
        REQUIRE(!r.whole);
        const auto back = AccountReport::read(r.toJson());
        REQUIRE((back && *back == r));

        for (const char* bad : { "-L", "", " a", "a/b", "a:b", "a\nb", "a,b", "$(x)|", "..", "\xff" })
        {
            REQUIRE_MESSAGE(!AccountReport::validName(bad), bad);
        }

        for (const char* good : { "anna", "a.b-c_d", "Anna M\xc3\xbcller", "svc$" })
        {
            REQUIRE_MESSAGE(AccountReport::validName(good), good);
        }

        for (const char* bad :
             {
                 R"({})", R"({"accounts":[{"name":"a","enabled":true,"admin":"no"}]})",
                 R"({"accounts":[{"name":"a","enabled":"yes","admin":"no","last":"yesterday"}]})",
                 R"({"accounts":[{"name":"a","enabled":"yes","admin":"no"},{"name":"a","enabled":"yes","admin":"no"}]})",
                 R"({"accounts":[{"name":"a","enabled":"yes","admin":"no","fixed":"no"}]})",
                 R"({"accounts":[],"reason":"No!"})", R"({"accounts":[],"more":1})"
             })
        {
            REQUIRE_MESSAGE(!AccountReport::read(*Json::parse(bad)), bad);
        }
    }

    void rulesCountOnlyWhatIsCertain()
    {
        AccountReport r;
        r.add({ "root", Is::Yes, Is::Yes, {}, Fixed::System });
        r.add({ "anna", Is::Yes, Is::Yes, {}, Fixed::No });
        r.add({ "bob", Is::Yes, Is::No, {}, Fixed::No });
        r.add({ "old", Is::No, Is::Unknown, {}, Fixed::No }); // locked: whatever it was
        UPDRAFT_COMPARE(r.facts()["accounts.admins"].asNumber(), 1.0);
        UPDRAFT_COMPARE(r.facts()["accounts.enabled"].asNumber(), 2.0);
        AccountReport unclear = r;
        unclear.add({ "carl", Is::Yes, Is::Unknown, {}, Fixed::No });
        UPDRAFT_COMPARE(unclear.facts()["accounts.admins"].asString(), std::string("unknown"));
        UPDRAFT_COMPARE(unclear.facts()["accounts.enabled"].asNumber(), 3.0);

        for (AccountReport not_ : { r, r })
        {
            not_.whole = false;
            UPDRAFT_COMPARE(not_.facts()["accounts.enabled"].asString(), std::string("unknown"));
        }

        AccountReport none;
        none.reason = "unsupported";
        UPDRAFT_COMPARE(none.facts()["accounts.admins"].asString(), std::string("unknown"));
    }

    void sudoRules()
    {
        const auto may = [](const std::string& rule, const std::string& who = "anna")
        {
            const SudoRules r = SudoRules::parse(rule);
            const May m = who[0] == '%' ? r.group(who.substr(1)) : r.user(who);
            return std::string(m == May::Yes  ? "yes"
                               : m == May::No ? "no"
                                              : "unclear") +
                   (r.allUnclear() ? " all" : "");
        };

        for (const char* full :
             {
                 "anna ALL=(ALL) ALL", "anna ALL=(ALL:ALL) NOPASSWD:ALL",
                 "anna\tALL = ( ALL : ALL ) NOPASSWD: SETENV: ALL # all", "anna ALL=ALL", "anna ALL=(ALL) \\\n  ALL"
             })
        {
            UPDRAFT_COMPARE(may(full), std::string("yes"));
        }

        UPDRAFT_COMPARE(may("%wheel ALL=(ALL) ALL", "%wheel"), std::string("yes"));
        UPDRAFT_COMPARE(may("%wheel ALL=(ALL) ALL", "wheel"), std::string("no"));

        for (const char* part :
        {
            "anna ALL=(ALL) /usr/bin/apt", "anna host1=(ALL) ALL", "anna ALL=(www-data) ALL",
            "anna ALL=(ALL) ALL, !/bin/su", "anna ALL=(ALL) ALL\nanna ALL=(ALL) !ALL"
        })
        {
            UPDRAFT_COMPARE(may(part), std::string("unclear"));
        }

        UPDRAFT_COMPARE(may("anna ALL=(ALL) ALL\nanna ALL=NOPASSWD: /usr/bin/apt"),
                        std::string("yes")); // more, not less

        for (const char* anybody :
             {
                 "ADMINS ALL=(ALL) ALL", "ALL ALL=(ALL) ALL", "+net ALL=(ALL) ALL", "#1000 ALL=(ALL) ALL",
                 "bob,anna ALL=(ALL) ALL", "\"an na\" ALL=(ALL) ALL", "@include relative", "anna ALL=(ALL) \\"
             })
        {
            UPDRAFT_COMPARE(may(anybody), std::string("no all"));
        }

        for (const char* nothing :
             { "", "# anna ALL=(ALL) ALL", "Defaults:anna !requiretty", "User_Alias ADMINS = anna" })
        {
            UPDRAFT_COMPARE(may(nothing), std::string("no"));
        }
    }

    void aLinuxMachine()
    {
        Linux box;
        UPDRAFT_COMPARE(said(box.read()), std::string("anna yes yes; bob yes no; keys no no; root no yes system; "));
#ifndef _WIN32
        REQUIRE(Fs::makeDirs(box.at("/home/keys/.ssh")));
        REQUIRE(::mkfifo(box.at("/home/keys/.ssh/authorized_keys").c_str(), 0600) ==
                0); // its owner may put a pipe there: nobody waits for it
        UPDRAFT_COMPARE(said(box.read()), std::string("anna yes yes; bob yes no; keys no no; root no yes system; "));
        REQUIRE(Fs::remove(box.at("/home/keys/.ssh/authorized_keys")));
#endif
        box.put("/home/keys/.ssh/authorized_keys", "ssh-ed25519 AAAA keys\n"); // a locked password does not stop a key
        box.put("/etc/sudoers.d/90-cloud", "keys ALL=(ALL) NOPASSWD:ALL\n");
        box.put("/etc/sudoers.d/old.bak", "bob ALL=(ALL) ALL\n"); // sudo does not read it
        UPDRAFT_COMPARE(said(box.read(1002)),
                        std::string("anna yes yes; bob yes no; keys yes yes own; root no yes system; "));
        box.put("/etc/sudoers.d/more", "bob ALL=(ALL) /usr/bin/apt\n");
        REQUIRE_MESSAGE(Text::contains(said(box.read()), "bob yes unknown"), said(box.read()));
        box.put("/etc/nsswitch.conf", "passwd: files\nsudoers: files sss\n");
        REQUIRE_MESSAGE(Text::contains(said(box.read()), "anna yes yes; bob yes unknown"), said(box.read()));
        REQUIRE(Fs::remove(box.at("/etc/shadow")));
        REQUIRE_MESSAGE(Text::contains(said(box.read()), "anna unknown yes"), said(box.read()));
        REQUIRE(Fs::remove(box.at("/etc/passwd")));
        UPDRAFT_COMPARE(said(box.read()), std::string("failed"));
    }

    void lockingAndRights()
    {
        Linux box;
        UPDRAFT_COMPARE(box.change(Op::Lock, "bob"), std::string("applied"));
        UPDRAFT_COMPARE(box.ran.back(),
                        std::string("usermod -L -e 1 bob")); // the end of the account, not only its password
        UPDRAFT_COMPARE(box.change(Op::Lock, "bob"), std::string("applied unchanged"));
        UPDRAFT_COMPARE(box.change(Op::Unlock, "bob"), std::string("applied"));
        UPDRAFT_COMPARE(box.change(Op::Admin, "bob"), std::string("applied"));
        UPDRAFT_COMPARE(box.ran.back(), std::string("usermod -a -G sudo bob"));
        UPDRAFT_COMPARE(box.change(Op::NoAdmin, "anna"), std::string("applied"));
        UPDRAFT_COMPARE(box.ran.back(), std::string("gpasswd -d anna sudo"));
        UPDRAFT_COMPARE(said(box.read()), std::string("anna yes no; bob yes yes; keys no no; root no yes system; "));
    }

    void whatIsNeverDone()
    {
        Linux box;
        UPDRAFT_COMPARE(box.change(Op::Lock, "root"), std::string("refused system-account"));
        UPDRAFT_COMPARE(box.change(Op::Lock, "nobody"), std::string("refused no-account"));
        UPDRAFT_COMPARE(box.change(Op::Lock, "daemon"), std::string("refused no-account"));
        UPDRAFT_COMPARE(box.change(Op::Lock, "anna"),
                        std::string("refused last-admin")); // root has no password and no key
        UPDRAFT_COMPARE(box.change(Op::NoAdmin, "anna"), std::string("refused last-admin"));
        UPDRAFT_COMPARE(box.change(Op::Lock, "bob", 1001), std::string("refused own-account"));
        box.put("/etc/sudoers.d/a", "bob ALL=(ALL) ALL\n");
        UPDRAFT_COMPARE(box.change(Op::NoAdmin, "bob"), std::string("refused sudo-rules"));
        box.put("/etc/sudoers.d/a", "bob ALL=(ALL) /bin/ls\n");
        UPDRAFT_COMPARE(box.change(Op::NoAdmin, "bob"), std::string("refused admin-unknown"));
        box.put("/etc/sudoers", "root ALL=(ALL) ALL\n");
        UPDRAFT_COMPARE(box.change(Op::Admin, "bob"), std::string("refused no-admin-group"));
        REQUIRE(box.ran.empty());
        Linux other;
        other.broken = true;
        UPDRAFT_COMPARE(other.change(Op::Lock, "bob"), std::string("failed not-changed")); // whatever the tool says
        LinuxAccounts bare(
            other.dir.path(),
            [](const auto&, const auto&)
            {
                return Outcome();
            },
            0);
        UPDRAFT_COMPARE(AccountSystem::carryOut(bare, { Op::Lock, "bob" }).code, std::string("no-tool"));
    }

    void macOs()
    {
        UPDRAFT_COMPARE(MacAccounts::enabledFrom("Policy allows user <anna> to authenticate\n"), Is::Yes);
        UPDRAFT_COMPARE(MacAccounts::enabledFrom("User <anna> is not allowed to authenticate: Account is disabled.\n"),
                        Is::No);
        UPDRAFT_COMPARE(
            MacAccounts::enabledFrom("User <anna> is not be allowed to authenticate until password is changed: x\n"),
            Is::Yes);
        UPDRAFT_COMPARE(MacAccounts::enabledFrom("what?"), Is::Unknown);
        std::vector<std::string> ran;
        MacAccounts mac(
            [&](const std::string& tool, const std::vector<std::string>& args)
            {
                const std::string line = tool.substr(tool.rfind('/') + 1) + " " + Text::join(args, " ");
                ran.push_back(line);

                if (line == "dscl . -list /Users UniqueID")
                {
                    return printed(
                        "_mbsetupuser  248\nanna     501\nit admin       502\nnobody   -2\nroot   0\ndaemon 1\n");
                }

                if (tool == "/usr/bin/dscl")
                {
                    return printed("No such key: AuthenticationAuthority\n");
                }

                if (args[0] == "checkmembership")
                {
                    return printed(args[2] == "anna" ? "user is a member of the group\n"
                                                     : "user is not a member of the group\n");
                }

                return printed("Policy allows user <x> to authenticate\n");
            },
            [](const std::string&)
            {
                return std::string();
            },
            0);
        UPDRAFT_COMPARE(said(mac.read()), std::string("anna yes yes; it admin yes no; root no yes system; "));
        mac.apply({ Op::Lock, "it admin" });
        UPDRAFT_COMPARE(ran.back(), std::string("pwpolicy -u it admin disableuser"));
        mac.apply({ Op::NoAdmin, "anna" });
        UPDRAFT_COMPARE(ran.back(), std::string("dseditgroup -o edit -d anna -t user admin"));
    }

    // One after another, each seeing what the one before did; what was cut off is not repeated.
    void changesTakeTurns()
    {
        Linux box;
        box.swap("/etc/group", "sudo:x:27:anna", "sudo:x:27:anna,bob");
        test::TestLoop::install();
        std::vector<std::string> results;
        std::string saved;
        AccountKeeper keeper(test::TestLoop::loop(),
                             {
                                 [&](const std::string& id, const AccountSystem::Outcome& o)
                                 {
                                     results.push_back(id + " " + o.outcome + " " + o.code);
                                 },
                                 [&](const std::string& ids)
                                 {
                                     saved = ids;
                                 }
                             },
                             [&](const auto&)
                             {
                                 return std::make_unique<LinuxAccounts>(box.system());
                             });
        UPDRAFT_COMPARE(keeper.add("c1", { Op::NoAdmin, "anna" }), std::string());
        UPDRAFT_COMPARE(keeper.add("c2", { Op::NoAdmin, "bob" }), std::string());
        UPDRAFT_COMPARE(saved, std::string("c1,c2"));
        UPDRAFT_TRY(results.size() == 2, 10000);
        UPDRAFT_COMPARE(results[0], std::string("c1 applied "));
        UPDRAFT_COMPARE(results[1], std::string("c2 refused last-admin"));
        UPDRAFT_COMPARE(saved, std::string());
        std::vector<std::string> cut;
        AccountKeeper::abandon("c3,c4",
                               [&](const std::string& id)
                               {
                                   cut.push_back(id);
                               });
        UPDRAFT_COMPARE(Text::join(cut, " "), std::string("c3 c4"));
    }

    void thisMachine()
    {
        const AccountReport r = AccountSystem::collect({});
        REQUIRE(AccountReport::read(r.toJson()));
#ifdef __APPLE__
        REQUIRE(r.find("root"));
        REQUIRE(r.accounts.size() > 1);

        for (const auto& a : r.accounts)
        {
            REQUIRE_MESSAGE((a.enabled != Is::Unknown && a.admin != Is::Unknown), a.name);
        }
#endif
    }

    // Whoever had the rights for a time may have used them: what was given goes, and what they added is seen.
    void aTimeEndsOnLinux()
    {
        Linux box;
        const auto end = [&]
        {
            LinuxAccounts s = box.system();
            const auto o = AccountSystem::endTerm(s, "bob", false);
            return o.outcome + (o.code.empty() ? "" : " " + o.code);
        };

        UPDRAFT_COMPARE(end(), std::string("applied unchanged"));
        UPDRAFT_COMPARE(box.change(Op::Admin, "bob"), std::string("applied"));
        UPDRAFT_COMPARE(end(), std::string("applied"));
        UPDRAFT_COMPARE(box.change(Op::Admin, "bob"), std::string("applied"));
        box.put("/etc/sudoers.d/mine", "bob ALL=(ALL) ALL\n");
        UPDRAFT_COMPARE(end(), std::string("failed sudo-rules"));
        REQUIRE(Text::contains(box.text("/etc/group"), "sudo:x:27:anna\n")); // the group is gone all the same
        box.put("/etc/sudoers.d/mine", "bob ALL=(ALL) /bin/ls\n");
        UPDRAFT_COMPARE(end(), std::string("failed sudo-rules"));
    }
};

UPDRAFT_CASE(TstLocalAccounts, whatIsSentIsReadBack)
UPDRAFT_CASE(TstLocalAccounts, rulesCountOnlyWhatIsCertain)
UPDRAFT_CASE(TstLocalAccounts, sudoRules)
UPDRAFT_CASE(TstLocalAccounts, aLinuxMachine)
UPDRAFT_CASE(TstLocalAccounts, lockingAndRights)
UPDRAFT_CASE(TstLocalAccounts, whatIsNeverDone)
UPDRAFT_CASE(TstLocalAccounts, macOs)
UPDRAFT_CASE(TstLocalAccounts, changesTakeTurns)
UPDRAFT_CASE(TstLocalAccounts, thisMachine)
UPDRAFT_CASE(TstLocalAccounts, aTimeEndsOnLinux)
