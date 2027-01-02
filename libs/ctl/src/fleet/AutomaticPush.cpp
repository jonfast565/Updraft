#include "fleet/AutomaticPush.h"

#include "fleet/FleetVerb.h"
#include "fleet/ParcelFiles.h"
#include "ResultsCommand.h"
#include "SealedCommand.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandCodec.h"

#include <cstdlib>
#include <iostream>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::fleet::Command;
using updraft::fleet::CommandAction;

std::string AutomaticPush::problem() const
{
    for (const char* option :
         { "all", "group", "tag", "where", "two-people", "snapshot-first", "leave-out", "dry-run", "accept-license" })
    {
        if (m_p.isSet(option))
        {
            return std::string("--automatic can't be used with --") + option;
        }
    }

    if (m_p.values("machine").empty())
    {
        return "--automatic reaches named machines only: --machine ID";
    }

    if (m_p.value("reason").empty())
    {
        return "--automatic needs --reason TEXT: nobody else can say what it was for";
    }

    return m_p.isSet("get") && m_p.value("out").empty()
               ? "--automatic with --get needs --out FOLDER: the files can be opened by this run alone"
               : "";
}

Json AutomaticPush::wanted(const Command& command) const
{
    Json out = Json::Object{};

    const Json whole = Json::parse(updraft::fleet::CommandCodec::encode(command)).value_or(Json());
    for (const auto& [name, value] : whole.object())
    {
        if (name != "v" && name != "id" && name != "account" && name != "serial" && name != "issued" &&
            name != "expires")
        {
            out.set(name, value);
        }
    }

    if (command.action == CommandAction::FileJob)
    {
        const auto& job = command.fileJob;
        Json file = Json().set("letter", job.letter());

        if (!job.parcel.empty())
        {
            file.set("parcel", job.parcel).set("size", std::int64_t(job.size));
        }

        out.set("file_job", job.back ? file.set("back", true) : file);
    }

    return out;
}

int AutomaticPush::run(PushAction& content) const
{
    if (const std::string why = problem(); !why.empty())
    {
        std::cerr << "error: " << why << "\n";
        return FleetVerb::kUsage;
    }

    updraft::fleet::CommandTarget target;
    target.machines = m_p.values("machine");

    const PushAction::Frame frame
    {
        target,
        updraft::base::Time::now(),
        0,
        content.minutes()
    };

    if (const auto tried = content.build(frame); !tried.command)
    {
        std::cerr << "error: " << tried.error << "\n";
        return FleetVerb::kUsage;
    }

    if (const std::string why = content.bring(); !why.empty())
    {
        return FleetVerb::fail(why);
    }

    return send(content, frame);
}

int AutomaticPush::send(PushAction& content, const PushAction::Frame& frame) const
{
    auto built = content.build(frame);
    const bool back = built.command && built.command->fileJob.back;
    const auto mine = back ? Crypto::generateKeyPair() : Crypto::KeyPair(); // for this run, and never stored

    if (!built.command)
    {
        content.takeBack();
        return FleetVerb::fail(built.error);
    }

    if (back)
    {
        built.command->fileJob.readers = { mine.publicKey };
    }

    Json body = Json().set("command", wanted(*built.command)).set("reason", m_p.value("reason"));

    if (m_p.isSet("valid-for"))
    {
        body.set("valid_minutes", std::atoi(m_p.value("valid-for").c_str()));
    }

    std::string why;
    const auto sent = m_admin.call("POST", "/admin/automation/run", body.dump(), &why);

    if (!sent)
    {
        content.takeBack();
        return FleetVerb::fail(why);
    }

    const std::string id = (*sent)["id"].asString();

    std::cerr << "queued " << id << "\n";
    return m_p.isSet("wait") || back ? after(id, back, mine.secretKey) : (std::cout << id << "\n", FleetVerb::kOk);
}

int AutomaticPush::after(const std::string& id, bool files, const std::string& secretKey) const
{
    std::string why;
    const auto reader = SealedCommand::reader(m_p, &why);

    if (!reader)
    {
        return FleetVerb::fail(why + " (the command was sent)");
    }

    const int rc = files ? ResultsCommand::beside(m_p, id, reader) : ResultsCommand::afterPush(m_p, id, reader);
    if (rc != FleetVerb::kOk || !files)
    {
        return rc;
    }

    const auto parcels = m_admin.call("GET", "/admin/files/" + id, {}, &why);

    return parcels ? ParcelFiles(m_p, m_admin, id, { secretKey }).save((*parcels)["parcels"]) : FleetVerb::fail(why);
}
