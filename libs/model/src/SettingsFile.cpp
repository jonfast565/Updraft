#include "updraft/model/SettingsFile.h"

#include "updraft/model/MachineKey.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Time;

std::string SettingsFile::dump() const
{
    return Json()
               .set("format", 1)
               .set("part", SettingsSchema::partName(part))
               .set("serial", serial)
               .set("machine", machine)
               .set("issued", Time::toIso(issued))
               .set("settings", settings)
               .dump(1) +
           "\n";
}

const char* SettingsFile::rightFor(Part part)
{
    return part == Part::Everyday    ? Right::kSettings
           : part == Part::Protected ? Right::kProtectedSettings
                                     : Right::kSoftware;
}

std::optional<SettingsFile> SettingsFile::parse(std::string_view json, std::string* why)
{
    const auto fail = [why](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    const auto o = json.size() <= kMaxBytes ? Json::parse(json) : std::nullopt;

    if (!o || !o->isObject() || o->size() != 6 || (*o)["format"].integer() != 1)
    {
        return fail("that is no settings file");
    }

    SettingsFile file;
    const auto& parts = SettingsSchema::parts();

    const auto matches = [&](Part p)
    {
        return (*o)["part"].asString() == SettingsSchema::partName(p);
    };

    const auto part = std::find_if(parts.begin(), parts.end(), matches);

    if (part == parts.end())
    {
        return fail("part must be everyday, protected or software");
    }

    file.part = *part;

    const auto serial = (*o)["serial"].integer();
    const auto issued = Time::parseIso((*o)["issued"].asString());

    file.machine = (*o)["machine"].asString();

    if (!serial || *serial < 1 || !issued || !MachineKey::validId(file.machine))
    {
        return fail("settings need a serial, a time and a machine");
    }

    file.serial = *serial;
    file.issued = *issued;
    file.settings = (*o)["settings"];

    if (const std::string bad = SettingsSchema::problem(file.settings, file.part); !bad.empty())
    {
        return fail(bad);
    }

    return file;
}

std::optional<SettingsFile> SettingsFile::open(std::string_view json, std::string_view sigFile, const Trust& trust,
                                               std::string_view machine, base::TimePoint now, std::string* why)
{
    // Whether anyone who may sign settings did, before a word of it is read; then whether they may set this part.
    std::string first;
    bool approvedByOne = false;

    for (const Part p : SettingsSchema::parts())
    {
        const std::string bad = trust.verify(DocumentKind::Settings, rightFor(p), json, sigFile, machine, now);
        if (bad.empty())
        {
            approvedByOne = true;
        }
        else if (first.empty())
        {
            first = bad;
        }
    }

    if (!approvedByOne)
    {
        if (why)
        {
            *why = first;
        }

        return std::nullopt;
    }

    auto parsed = parse(json, why);

    if (!parsed)
    {
        return std::nullopt;
    }

    const std::string bad = trust.verify(DocumentKind::Settings, rightFor(parsed->part), json, sigFile, machine, now);
    if (!bad.empty() || parsed->machine != machine)
    {
        if (why)
        {
            *why = bad.empty() ? "these settings are for another machine" : bad;
        }

        return std::nullopt;
    }

    return parsed;
}

} // namespace updraft
