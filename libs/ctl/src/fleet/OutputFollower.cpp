#include "OutputFollower.h"

#include "fleet/FleetVerb.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/sealed_script/PageReader.h"

#include <chrono>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <utility>

bool OutputFollower::automatic(const std::string& id, updraft::sealed_script::PageReader& reader) const
{
    std::string why;
    const auto answer = m_admin.call("GET", "/admin/commands/" + id + "/machines", {}, &why);

    return answer && (*answer)["automatic"].asBool() && approvedByAutomation(id, reader);
}

bool OutputFollower::approvedByAutomation(const std::string& id, updraft::sealed_script::PageReader& reader) const
{
    std::string why;
    const auto approvedAs = m_admin.call("GET", updraft::sealed_script::PageReader::envelopePath(id), {}, &why);

    return approvedAs && reader.automatic(id, *approvedAs);
}

std::optional<updraft::base::Json> OutputFollower::outputPage(const std::string& path, const std::string& log,
                                                              const std::string& machine, std::int64_t after,
                                                              std::string* why) const
{
    std::map<std::string, std::string> query
    {
        {
            "after",
            std::to_string(after)
        }
    };

    if (log.empty())
    {
        query["machine"] = machine;
    }

    return m_admin.call("GET", path, {}, why, query);
}

void OutputFollower::printChunks(const updraft::base::Json& page)
{
    for (const updraft::base::Json& chunk : page["chunks"].array())
    {
        const std::string& stream = chunk["stream"].asString();
        if (stream != "file" && stream != "sealed")
        {
            (stream == "err" ? std::cerr : std::cout) << chunk["data"].asString() << std::flush;
        }
    }
}

int OutputFollower::finish(const updraft::base::Json& page, const std::string& id, const std::string& log,
                           const std::string& machine, bool gone) const
{
    const std::string note = page["sealed"].asString();
    if (note == "forged" || note == "missing" || note == "server-part")
    {
        return FleetVerb::kFail;
    }

    return log.empty() ? result(id, machine, page["truncated"].asBool()) : installResult(machine, log, gone);
}

int OutputFollower::follow(const std::string& id, const std::string& log, const std::string& machine, int minutes,
                           updraft::sealed_script::PageReader* reader, bool automatic) const
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(minutes);
    std::string path = log.empty() ? updraft::sealed_script::PageReader::outputPath(id, automatic)
                                   : "/admin/machines/" + machine + "/installs/" + log + "/output";
    std::int64_t after = 0;
    std::string told;
    for (bool looked = false;;)
    {
        std::string why;
        auto page = outputPage(path, log, machine, after, &why);

        if (!page && minutes == kGuardedMinutes && std::chrono::steady_clock::now() < until)
        {
            // one lost answer does not end an hour's wait
            std::this_thread::sleep_for(std::chrono::seconds(3));
            continue;
        }

        if (!page)
        {
            return notKnown(why);
        }

        if (reader && log.empty())
        {
            page = updraft::fleet_client::ServerText::clean(
                reader->read(path + "?machine=" + machine + "&after=" + std::to_string(after), std::move(*page)));
        }

        if (reader && (*page)["sealed"].asString() == "unproven" && !std::exchange(looked, true))
        {
            // clear text: what was signed says how to read it
            path = updraft::sealed_script::PageReader::outputPath(id, approvedByAutomation(id, *reader));
            continue;
        }

        const bool gone = after == 0 && FleetVerb::saidRemoved(*page, "the output was ");

        const std::string note = (*page)["sealed"].asString();
        if (!note.empty() && note != std::exchange(told, note))
        {
            std::cerr << "(" << updraft::sealed_script::PageReader::text(note) << ")\n"; // before the text it is about
        }

        printChunks(*page);

        if (gone && (*page)["final"].asBool() && (*page)["removed"]["unfinished"].asInt() > 0)
        {
            return FleetVerb::kFail; // it never said how it ended
        }

        after = (*page)["next"].asInt(after);

        if ((*page)["more"].asBool())
        {
            continue;
        }

        if ((*page)["final"].asBool())
        {
            return finish(*page, id, log, machine, gone);
        }

        if (minutes == 0)
        {
            std::cerr << "(still running)\n";
            return FleetVerb::kOk;
        }

        if (std::chrono::steady_clock::now() >= until)
        {
            return kPending;
        }

        std::this_thread::sleep_for(std::chrono::seconds(3));
    }
}

int OutputFollower::installResult(const std::string& machine, const std::string& log, bool gone) const
{
    std::string why;
    const auto list = m_admin.call("GET", "/admin/machines/" + machine + "/installs", {}, &why);

    if (!list)
    {
        return notKnown(why);
    }

    for (const updraft::base::Json& i : (*list)["installs"].array())
    {
        if (i["log"].asString() != log)
        {
            continue;
        }

        std::cerr << "\n-- " << i["kind"].asString() << " " << i["product"].asString() << " " << i["version"].asString()
                  << ": " << i["state"].asString() << (i["truncated"].asBool() ? ", log truncated" : "") << "\n";

        const std::string& state = i["state"].asString();

        return state == "succeeded"                         ? FleetVerb::kOk
               : state == "failed" || state == "rolledback" ? FleetVerb::kFail
                                                            : kPending; // held, handed-off
    }

    return gone ? FleetVerb::kFail : notKnown("no such install log");
}

int OutputFollower::result(const std::string& id, const std::string& machine, bool truncated) const
{
    std::string why;
    const auto all = m_admin.call("GET", "/admin/commands/" + id + "/machines", {}, &why);

    if (!all)
    {
        return notKnown(why);
    }

    if (FleetVerb::saidRemoved(*all, "the command and its results were "))
    {
        return FleetVerb::kFail;
    }

    for (const updraft::base::Json& m : (*all)["machines"].array())
    {
        if (m["machine"].asString() != machine)
        {
            continue;
        }

        if (!m["install"].asString().empty())
        {
            return installResult(machine, id); // judged by how the install went
        }

        std::cerr << "\n-- " << m["outcome"].asString()
                  << (m["code"].asString().empty() ? "" : " (" + m["code"].asString() + ")");

        if (const std::string reason = updraft::fleet::Vms::reason(m["code"].asString()); !reason.empty())
        {
            std::cerr << ": " << reason;
        }

        if (m["exit_code"].isNull())
        {
            std::cerr << "\n";
            return m["outcome"].asString() == "applied" ? FleetVerb::kOk : FleetVerb::kFail;
        }

        std::cerr << ", exit code " << FleetVerb::num(m["exit_code"]) << (m["timed_out"].asBool() ? ", timed out" : "")
                  << ", " << FleetVerb::num(m["bytes"]) << " byte(s)" << (truncated ? ", output truncated" : "")
                  << "\n";

        for (const updraft::base::Json& c : m["checks"].array())
        {
            std::cerr << "   " << (c["pass"].asBool() ? "pass " : "FAIL ") << c["name"].asString() << "\n";
        }

        return m["outcome"].asString() == "applied" ? FleetVerb::kOk : FleetVerb::kFail;
    }

    return notKnown("no result from that machine yet");
}

int OutputFollower::notKnown(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kPending;
}
