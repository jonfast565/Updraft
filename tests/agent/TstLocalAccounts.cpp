// The accounts of a machine: the report as rules and the server read it, a fake Linux with its sudo rules, what macOS'
// tools print, and a signed change with everything that must be refused. Nothing here touches an account of this
// computer; `thisMachine` only reads.
#include "Linux.h"
#include "support/Test.h"
#include "support/TestLoop.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/AccountKeeper.h"
#include "updraft/machine_care/MacAccounts.h"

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

}

struct TstLocalAccounts
{
    void whatIsSentIsReadBack()
    {
        AccountReport report;

        report.add({ "bob", Is::Yes, Is::No, "never", Fixed::No });
        report.add({ "anna", Is::No, Is::Unknown, "2026-12-01T10:00:00Z", Fixed::Own });
        report.add({ "../x", Is::Yes, Is::Yes, {}, Fixed::No });
        REQUIRE(!report.whole);

        const auto back = AccountReport::read(report.toJson());

        REQUIRE((back && *back == report));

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
        AccountReport report;

        report.add({ "root", Is::Yes, Is::Yes, {}, Fixed::System });
        report.add({ "anna", Is::Yes, Is::Yes, {}, Fixed::No });
        report.add({ "bob", Is::Yes, Is::No, {}, Fixed::No });
        report.add({ "old", Is::No, Is::Unknown, {}, Fixed::No }); // locked: whatever it was
        UPDRAFT_COMPARE(report.facts()["accounts.admins"].asNumber(), 1.0);
        UPDRAFT_COMPARE(report.facts()["accounts.enabled"].asNumber(), 2.0);

        AccountReport unclear = report;

        unclear.add({ "carl", Is::Yes, Is::Unknown, {}, Fixed::No });
        UPDRAFT_COMPARE(unclear.facts()["accounts.admins"].asString(), std::string("unknown"));
        UPDRAFT_COMPARE(unclear.facts()["accounts.enabled"].asNumber(), 3.0);

        for (AccountReport not_ : { report, report })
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
            const SudoRules rules = SudoRules::parse(rule);
            const May currentMay = who[0] == '%' ? rules.group(who.substr(1)) : rules.user(who);

            return std::string(currentMay == May::Yes  ? "yes"
                               : currentMay == May::No ? "no"
                                                       : "unclear") +
                   (rules.allUnclear() ? " all" : "");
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

        const auto exec = [](const auto&, const auto&)
        {
            return Outcome();
        };

        LinuxAccounts bare(other.dir.path(), exec, 0);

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

        const auto exec = [&](const std::string& tool, const std::vector<std::string>& args)
        {
            const std::string line = tool.substr(tool.rfind('/') + 1) + " " + Text::join(args, " ");

            ran.push_back(line);

            if (line == "dscl . -list /Users UniqueID")
            {
                return Linux::printed(
                    "_mbsetupuser  248\nanna     501\nit admin       502\nnobody   -2\nroot   0\ndaemon 1\n");
            }

            if (tool == "/usr/bin/dscl")
            {
                return Linux::printed("No such key: AuthenticationAuthority\n");
            }

            if (args[0] == "checkmembership")
            {
                return Linux::printed(args[2] == "anna" ? "user is a member of the group\n"
                                                        : "user is not a member of the group\n");
            }

            return Linux::printed("Policy allows user <x> to authenticate\n");
        };

        const auto last = [](const std::string&)
        {
            return std::string();
        };

        MacAccounts mac(exec, last, 0);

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

        const auto keepResult = [&](const std::string& id, const AccountSystem::Outcome& o)
        {
            results.push_back(id + " " + o.outcome + " " + o.code);
        };

        const auto keepIds = [&](const std::string& ids)
        {
            saved = ids;
        };

        const auto make = [&](const auto&)
        {
            return std::make_unique<LinuxAccounts>(box.system());
        };

        AccountKeeper keeper(test::TestLoop::loop(), { keepResult, keepIds }, make);

        UPDRAFT_COMPARE(keeper.add("c1", { Op::NoAdmin, "anna" }), std::string());
        UPDRAFT_COMPARE(keeper.add("c2", { Op::NoAdmin, "bob" }), std::string());
        UPDRAFT_COMPARE(saved, std::string("c1,c2"));
        UPDRAFT_TRY(results.size() == 2, 10000);
        UPDRAFT_COMPARE(results[0], std::string("c1 applied "));
        UPDRAFT_COMPARE(results[1], std::string("c2 refused last-admin"));
        UPDRAFT_COMPARE(saved, std::string());

        std::vector<std::string> cut;

        const auto each = [&](const std::string& id)
        {
            cut.push_back(id);
        };

        AccountKeeper::abandon("c3,c4", each);
        UPDRAFT_COMPARE(Text::join(cut, " "), std::string("c3 c4"));
    }

    void thisMachine()
    {
        const AccountReport report = AccountSystem::collect({});

        REQUIRE(AccountReport::read(report.toJson()));
#ifdef __APPLE__
        REQUIRE(report.find("root"));
        REQUIRE(report.accounts.size() > 1);

        for (const auto& a : report.accounts)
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
            LinuxAccounts accounts = box.system();
            const auto endTerm = AccountSystem::endTerm(accounts, "bob", false);

            return endTerm.outcome + (endTerm.code.empty() ? "" : " " + endTerm.code);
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
