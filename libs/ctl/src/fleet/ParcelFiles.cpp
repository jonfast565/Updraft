#include "ParcelFiles.h"

#include "fleet/FleetApi.h"
#include "fleet/FleetVerb.h"
#include "NamedMachines.h"
#include "SealedCommand.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/file_post/FilePost.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/SealedLetter.h"

#include <algorithm>
#include <iostream>

using updraft::base::Fs;
using updraft::base::Json;
using updraft::file_post::FilePost;
using updraft::fleet::MachineLetter;

namespace
{

constexpr std::size_t kMaxLetter = 64 * 1024;

} // namespace

int ParcelFiles::save(const Json& parcels) const
{
    const std::string out = m_p.value("out");
    const auto wanted = m_p.values("machine");
    std::string why;
    const auto keys = m_keys.empty() ? updraft::keys::ApprovalKey::opening(m_p.value("key"), &why) : m_keys;

    if (keys.empty() || out.empty())
    {
        return FleetVerb::fail(out.empty() ? "files needs --out FOLDER" : why);
    }

    if (!Fs::makeDirs(out, &why))
    {
        return FleetVerb::fail("cannot create " + out + ": " + why);
    }

    const auto names = NamedMachines::read(m_p, m_p.value("server"));
    int saved = 0;
    int failed = 0;

    for (const Json& parcel : parcels.array())
    {
        const std::string& machine = parcel["machine"].asString();

        if (!wanted.empty() && std::ranges::find(wanted, machine) == wanted.end())
        {
            continue;
        }

        const std::string name = names.name(machine).empty() ? machine : names.name(machine);

        why = one(parcel, name, keys, SealedCommand::machineKeys(m_p, m_p.value("server"), machine));
        saved += why.empty();
        failed += !why.empty();

        if (!why.empty())
        {
            std::cerr << name << ": " << why << "\n";
        }
    }

    std::cerr << "files of " << saved << " machine(s) in " << out << "\n";
    return failed || !saved ? FleetVerb::kFail : FleetVerb::kOk;
}

std::string ParcelFiles::one(const Json& parcel, const std::string& name, const std::vector<std::string>& keys,
                             const std::vector<std::string>& machineKeys) const
{
    if (!parcel["ready"].asBool())
    {
        return "not all of it has arrived yet";
    }

    const std::string& machine = parcel["machine"].asString();
    const std::string letter =
        updraft::base::Crypto::fromBase64Up(parcel["letter"].asString(), kMaxLetter).value_or("");
    const std::string about = MachineLetter::aboutParcel(m_command, machine);

    std::string why = "nobody has vouched for this machine, so it can't be told whether these are its files";

    for (const std::string& machineKey : machineKeys)
    {
        for (const std::string& key : keys)
        {
            const auto with = [&key](std::string_view a, std::string_view l)
            {
                return updraft::SealedLetter::open(key, a, l);
            };

            const auto opened = MachineLetter::open(about, letter, with, machineKey, &why);

            if (!opened)
            {
                continue;
            }

            const std::string folder = FilePost::folderFor(name, m_p.value("out"));

            if (folder.empty())
            {
                return "no folder can be made for it";
            }

            std::cout << folder << "\n";
            return FilePost({ m_p.value("server"), FleetApi::tokenFor(m_p.value("server")) })
                .take({ m_command, machine, *opened, std::uint64_t(parcel["size"].asInt()) }, folder);
        }
    }

    return why;
}
