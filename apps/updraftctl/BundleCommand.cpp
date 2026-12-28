#include "BundleCommand.h"

#include "SealedCommand.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/BundleReader.h"
#include "updraft/keys/ApprovalKey.h"

#include <iostream>

using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Url;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

int fail(const std::string& why, int code = kFail)
{
    std::cerr << "error: " << why << "\n";
    return code;
}

}

std::string BundleCommand::filePieces(const Json& page)
{
    std::string out;

    for (const Json& chunk : page["chunks"].array())
    {
        if (chunk["stream"].asString() == "file")
        {
            out += chunk["data"].asString();
        }
    }

    return out;
}

std::optional<std::string> BundleCommand::pieces(const std::string& command, const std::string& machine,
                                                 const Call& call, std::string* why)
{
    std::string out;
    for (std::int64_t after = 0;;)
    {
        const auto page = call("/admin/commands/" + Url::percentEncode(command) +
                                   "/output?machine=" + Url::percentEncode(machine) + "&after=" + std::to_string(after),
                               why);

        if (!page)
        {
            return std::nullopt;
        }

        out += filePieces(*page);

        const std::int64_t following = (*page)["next"].asInt(after);
        if ((*page)["more"].asBool() && following > after)
        {
            after = following;
            continue;
        }

        if ((*page)["final"].asBool())
        {
            return out;
        }

        *why = "the machine has not finished sending them";

        return std::nullopt;
    }
}

int BundleCommand::save(const updraft::base::CommandLine& p, const Call& call)
{
    const std::string command = p.value("command");
    const std::string out = p.value("out");
    const auto machines = p.values("machine");

    if (command.empty() || machines.size() != 1 || out.empty())
    {
        return fail("files needs --command ID, one --machine ID, --key FILE and --out FILE.tar", kUsage);
    }

    if (Fs::existsAny(out))
    {
        return fail(out + " is already there", kUsage);
    }

    std::string why;
    const auto keys = updraft::keys::ApprovalKey::opening(p.value("key"), &why);

    if (keys.empty())
    {
        return fail(why, kUsage);
    }

    const auto text = pieces(command, machines[0], call, &why);

    if (!text)
    {
        return fail(why);
    }

    const auto machine = SealedCommand::machineKeys(p, { p.value("server"), p.value("token-file") }, machines[0]);
    updraft::bundle::BundleReader::Bundle bundle;

    for (const std::string& key : keys)
    {
        if (bundle = updraft::bundle::BundleReader::open(*text, key, command, machines[0], machine); bundle.ok())
        {
            break;
        }
    }

    if (!bundle.ok())
    {
        return fail(bundle.problem);
    }

    if (bundle.unchecked)
    {
        std::cerr << "warning: nobody has vouched for this machine, so it may not have sent these\n";
    }

    if (!Fs::writeFileAtomic(out, bundle.tar, Fs::Access::Private, &why))
    {
        return fail(why);
    }

    for (const std::string& f : bundle.files)
    {
        std::cout << f << "\n";
    }

    std::cerr << bundle.files.size() << " file(s) in " << out << "\n";
    return kOk;
}
