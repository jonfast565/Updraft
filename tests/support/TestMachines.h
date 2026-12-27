// +--------------------------------------------------------------------------------------------------+
// | File:        TestMachines.h                                                                      |
// | Description: Machines that join an in-process fleet server and sign what they send, as a real    |
// |              agent does.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Machines for suites that run the fleet server in process: each one joins with a code and signs what it sends, as a
// real agent does.
#include "Compare.h"
#include "Current.h"
#include "Fetch.h"
#include "FleetServer.h"
#include "Main.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"
#include "Wait.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <string>

namespace updraft::test
{

class TestMachines
{
public:
    // From here on, what Fetch sends to this server's /v1/ without a token (or with the admin token, which many helpers
    // send with everything) is signed by the machine that its body names.
    static void of(FleetServer& s)
    {
        const std::lock_guard l(lock());
        servers()[s.port()] = &s;
        Fetch::sign = &authorization;
    }

    // The Authorization header for one request; the machine joins first if it has to.
    static std::string authorization(const std::string& method, const std::string& url, const std::string& body,
                                     const std::string& given = {})
    {
        const std::lock_guard l(lock());
        const auto u = base::Url::parse(url);
        const auto it = u ? servers().find(std::uint16_t(u->port())) : servers().end();

        if (it == servers().end())
        {
            return {};
        }

        if (!given.empty() && given != "Bearer " + it->second->m_opt.adminToken)
        {
            return {};
        }

        const std::string machine = named(body);
        One& one = machines()[{ it->second->m_register->realm(), machine }];

        if (one.key.empty() || gone(*it->second, machine))
        {
            one.key = join(*it->second, machine);
        }

        MachineProof p;
        p.machine = machine;
        p.run = "00000000000000aa";
        const auto now =
            std::chrono::duration_cast<std::chrono::milliseconds>(base::Time::now().time_since_epoch()).count();
        p.counter = one.counter = std::max<std::int64_t>(one.counter + 1, now);
        return p.header({ method, u->path(), body }, it->second->m_register->realm(), one.key);
    }

    // What the server does once a minute, at a time of the suite's choosing. True: something changed.
    static bool followAssignments(FleetServer& s, base::TimePoint now)
    {
        bool changed = false;
        const auto tickAssignments = [&]
        {
            changed = s.m_assignments->tick(now);
        };

        s.exclusively(tickAssignments);
        return changed;
    }

    static MachineRegister& registerOf(FleetServer& s) { return *s.m_register; } // inside exclusively(), once it runs

    // The key that this machine joined with; "" while it has not.
    static std::string keyOf(FleetServer& s, const std::string& machine)
    {
        std::string key;
        const auto readKey = [&]
        {
            if (const auto r = s.m_db->queryRow("SELECT key FROM enrolled_machines WHERE machine = ?", { machine }))
            {
                key = base::Crypto::fromBase64(r->text(0), 32).value_or("");
            }
        };

        s.exclusively(readKey);
        return key;
    }

    // The other half, which stays on the machine.
    static std::string secretOf(FleetServer& s, const std::string& machine)
    {
        const std::lock_guard l(lock());
        return machines()[{ s.m_register->realm(), machine }].key;
    }

    static void vouch(FleetServer& s, const std::string& machine, const std::string& text)
    {
        const auto vouchNow = [&]
        {
            REQUIRE(s.m_register->vouch(machine, base::Json().set("vouch", text), base::Time::now()).status == 200);
        };

        s.exclusively(vouchNow);
    }

    // The server names another key as this machine's, as one that somebody broke into could.
    // The server forgets that a command has a schedule, and remembers it again: then only its runs can't be asked for.
    static void hideSchedule(FleetServer& s, const std::string& command, bool hidden)
    {
        const std::string sql = hidden ? "UPDATE commands SET sent_schedule = schedule, schedule = NULL WHERE id = ?"
                                       : "UPDATE commands SET schedule = sent_schedule WHERE id = ?";
        const auto addCommands = [&]
        {
            if (hidden)
            {
                REQUIRE(s.m_db->execute("ALTER TABLE commands ADD COLUMN sent_schedule TEXT", {}));
            }

            REQUIRE(s.m_db->execute(sql, { command }));
        };

        s.exclusively(addCommands);
    }

    static void swapKey(FleetServer& s, const std::string& machine, const std::string& key)
    {
        const auto replaceKey = [&]
        {
            REQUIRE(s.m_db->execute("UPDATE enrolled_machines SET key = ? WHERE machine = ?",
                                    { base::Crypto::toBase64(key), machine }));
        };

        s.exclusively(replaceKey);
    }

    // The machine joins at once, with this key; returns what its state folder has to say of the server (Joined::in).
    static std::string joinAs(FleetServer& s, const std::string& machine, const base::Crypto::KeyPair& pair)
    {
        join(s, machine, pair);
        return s.m_register->realm();
    }

    // Leaves a code where an agent with this state folder looks for one.
    static void letIn(FleetServer& s, const std::string& stateDir)
    {
        const EnrolCode c = code(s);
        std::string why;
        REQUIRE_MESSAGE(base::Fs::makeDirs(stateDir), stateDir);
        REQUIRE_MESSAGE(base::Fs::writeFileAtomic(stateDir + "/enrol.code", c.text(), base::Fs::Access::Private, &why),
                        why);
    }

    // What the server makes of a report of this machine, whoever has its key; for a machine that a real agent runs as
    // well.
    static base::Json report(FleetServer& s, const std::string& machine, const base::Json& sent)
    {
        base::Json answer;
        const auto takeReport = [&]
        {
            answer = s.takeReports(machine, sent);
        };

        s.exclusively(takeReport);
        s.m_live->reported(machine, sent);
        return answer;
    }

private:
    struct One
    {
        std::string key;
        std::int64_t counter = 0;
    };

    static std::mutex& lock()
    {
        static std::mutex m;
        return m;
    }

    static std::map<std::uint16_t, FleetServer*>& servers()
    {
        static std::map<std::uint16_t, FleetServer*> s;
        return s;
    }

    static std::map<std::pair<std::string, std::string>, One>& machines()
    {
        static std::map<std::pair<std::string, std::string>, One> m;
        return m;
    }

    static std::string named(const std::string& body)
    {
        const auto o = base::Json::parse(body).value_or(base::Json());
        for (const std::string& m : { o["machine"].asString(), o["reports"][0]["machine"].asString() })
        {
            if (MachineKey::validId(m))
            {
                return m;
            }
        }

        return std::string(32, 'e');
    }

    static EnrolCode newCode()
    {
        return *EnrolCode::from(base::Crypto::randomBytes(EnrolCode::kHalf), base::Crypto::generateKeyPair().secretKey);
    }

    static EnrolCode code(FleetServer& s)
    {
        const EnrolCode c = newCode();
        const auto now = base::Time::now();
        const auto addCode = [&]
        {
            const auto a = s.m_register->addCode(base::Json()
                                                     .set("hash", c.hash())
                                                     .set("uses", 1)
                                                     .set("until", base::Time::toIso(now + std::chrono::hours(24))),
                                                 "test", now);
            REQUIRE_MESSAGE(a.status == 200, a.body.dump());
        };

        s.exclusively(addCode);
        return c;
    }

    static bool gone(FleetServer& s, const std::string& machine) // forgotten, so it has to join again
    {
        bool here = false;
        const auto lookForMachine = [&]
        {
            here = s.m_db->queryRow("SELECT machine FROM enrolled_machines WHERE machine = ?", { machine }).has_value();
        };

        s.exclusively(lookForMachine);
        return !here;
    }

    static std::string join(FleetServer& s, const std::string& machine,
                            const base::Crypto::KeyPair& pair = base::Crypto::generateKeyPair())
    {
        const EnrolCode c = code(s);
        const auto enrol = [&]
        {
            const auto a = s.m_register->enrol(base::Json()
                                                   .set("code", base::Crypto::toBase64(c.open()))
                                                   .set("statement", MachineKey::make(machine, pair.secretKey))
                                                   .set("check", EnrolCode::check(c.secret(), machine, pair.publicKey)),
                                               base::Time::now());
            REQUIRE_MESSAGE(a.status == 200, a.body.dump());
        };

        s.exclusively(enrol);
        return pair.secretKey;
    }
};

} // namespace updraft::test
