#include "updraft/model/SoftwareOffer.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <map>

namespace updraft
{

std::string SoftwareOffer::install() const
{
    const Catalog::Package* package = m.package;

    if (!m.portal)
    {
        return "off";
    }

    if (m.working)
    {
        return "working";
    }

    if (m.managed)
    {
        return "managed";
    }

    if (!package || (!m.chosen && (!package->listed || !package->isFor(m.groups))))
    {
        return "not-offered";
    }

    if (const std::string why = inTheWay(); !why.empty())
    {
        return why;
    }

    return package->approval && !m.chosen ? "approval" : "";
}

std::string SoftwareOffer::inTheWay() const
{
    if (!m.grant)
    {
        return "not-granted";
    }

    if (!m.installed.empty() && !m.newer)
    {
        return "installed";
    }

    if (!m.package->runsOn(m.platform))
    {
        return "other-platform";
    }

    if (!m.target.empty())
    {
        return m.target;
    }

    if (m.paused)
    {
        return "paused";
    }

    if (m.grant->vendor && !m.vendors)
    {
        return "vendor-off";
    }

    return m.system;
}

std::string SoftwareOffer::assign() const
{
    if (m.working)
    {
        return "working";
    }

    if (m.managed)
    {
        return "managed";
    }

    return m.package ? inTheWay() : "not-offered";
}

std::string SoftwareOffer::remove(bool person) const
{
    const Catalog::Package* package = m.package;

    if (person && !m.portal)
    {
        return "off";
    }

    if (m.managed)
    {
        return "managed";
    }

    if (m.installed.empty())
    {
        return "not-installed";
    }

    if (m.working)
    {
        return "working";
    }

    if (person && !m.chosen && !(package && package->listed))
    {
        return "not-offered";
    }

    if (person && m.required)
    {
        return "required";
    }

    if (person && package && !package->removable)
    {
        return "not-removable";
    }

    return m.removal;
}

std::string SoftwareOffer::request() const
{
    if (install() != "approval")
    {
        return "not-needed";
    }

    return !m.requests ? "off" : m.asked && !m.denied ? "asked" : "";
}

std::string SoftwareOffer::state() const
{
    const std::string why = install();

    if (why == "working")
    {
        return "working";
    }

    if (m.waiting)
    {
        return "waiting";
    }

    if (!m.installed.empty())
    {
        return !m.grant && !m.managed ? "withdrawn" : m.newer ? "update" : "installed";
    }

    return why.empty() || why == "approval" ? "available" : "unavailable";
}

SoftwareOffer::Standing SoftwareOffer::standing(std::string_view state, std::string_view install,
                                                std::string_view request)
{
    static const std::map<std::string_view, Standing> all =
    {
        {
            "update",
            Standing::UpdateReady
        },
        {
            "waiting",
            Standing::Waiting
        },
        {
            "installed",
            Standing::Installed
        },
        {
            "withdrawn",
            Standing::Withdrawn
        }
    };

    if (const auto it = all.find(state); it != all.end())
    {
        return it->second;
    }

    if (install == "approval")
    {
        return request == "asked" ? Standing::Asked : Standing::NeedsApproval;
    }

    return state == "available" ? Standing::Available : Standing::Unavailable;
}

SoftwareOffer::Mark SoftwareOffer::mark(Standing standing)
{
    switch (standing)
    {
    case Standing::Available:
        return Mark::Nothing;
    case Standing::Installed:
        return Mark::Tick;
    case Standing::NeedsApproval:
        return Mark::Lock;
    default:
        return Mark::Words;
    }
}

bool SoftwareOffer::wanted(Wanted what, Standing standing, bool installed)
{
    switch (what)
    {
    case Wanted::Any:
        return true;
    case Wanted::Available:
        return standing == Standing::Available;
    case Wanted::Installed:
        return installed;
    case Wanted::Updates:
        return standing == Standing::UpdateReady || standing == Standing::Waiting;
    case Wanted::Approval:
        return standing == Standing::NeedsApproval || standing == Standing::Asked;
    case Wanted::Unavailable:
        return standing == Standing::Unavailable;
    }

    return false;
}

bool SoftwareOffer::validNote(std::string_view note)
{
    const auto matches = [](unsigned char c)
    {
        return (c < 0x20 && c != '\n') || c == 0x7f;
    };

    return base::Text::utf16Length(note) <= kMaxNote && std::none_of(note.begin(), note.end(), matches);
}

std::string SoftwareOffer::text(std::string_view why)
{
    static const std::map<std::string_view, const char*> all =
    {
        {
            "off",
            "This is turned off on this computer."
        },
        {
            "working",
            "Updraft is working on it."
        },
        {
            "managed",
            "This computer's settings manage it."
        },
        {
            "not-offered",
            "It is not offered to this computer."
        },
        {
            "not-granted",
            "It isn't approved for this computer."
        },
        {
            "installed",
            "It is installed."
        },
        {
            "not-installed",
            "It is not installed."
        },
        {
            "other-platform",
            "It is not made for this system."
        },
        {
            "old-system",
            "It needs a newer version of this system."
        },
        {
            "no-desktop",
            "It needs a computer with a desktop."
        },
        {
            "policy",
            "The list of versions could not be read."
        },
        {
            "no-version",
            "There is no version for this computer yet."
        },
        {
            "goes-back",
            "An administrator has to allow the older version."
        },
        {
            "not-yet",
            "It can be installed later."
        },
        {
            "paused",
            "Updates are paused."
        },
        {
            "vendor-off",
            "Vendors' installers are turned off on this computer."
        },
        {
            "packages-off",
            "System packages are turned off on this computer."
        },
        {
            "approval",
            "It must be requested."
        },
        {
            "not-removable",
            "It may not be removed."
        },
        {
            "required",
            "Your administrator wants it to stay."
        },
        {
            "failed",
            "It could not be installed."
        },
        {
            "removed",
            "Somebody removed it there."
        },
        {
            "attended",
            "Its installer needs somebody there."
        },
        {
            "held",
            "It waits for the maintenance window."
        },
        {
            "by-hand",
            "It can only be removed by hand."
        },
        {
            "not-needed",
            "No request is needed."
        },
        {
            "asked",
            "It was asked for already."
        },
        {
            "note",
            "The note is too long, or has characters that can't be used."
        },
    };

    const auto it = all.find(why);

    return it == all.end() ? std::string(why) : it->second;
}

} // namespace updraft
