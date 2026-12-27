#include "updraft/agent/SystemParts.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <set>
#include <utility>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;
using manage::AtStart;
using manage::Service;
using manage::ServiceOp;
using manage::ServiceState;
using uds::Files;
using Is = SystemState::Is;
using Readers = SystemItem::Readers;

// ---- services -----------------------------------------------------------------------------------------------------------------------

SystemServices::Found SystemServices::find(const std::string& name)
{
    if (!m_machine)
    {
        return { "unsupported", {} };
    }

    if (!m_all)
    {
        m_all = m_machine->services();
    }

    if (!m_all->reason.empty())
    {
        return { m_all->reason, {} };
    }

    const std::string low = Text::lowerUnicode(name);
    const auto is = [&](const Service& s)
    {
        return s.name == name || s.name == name + ".service" ||
               (SystemRecordFile::here() == "windows" && Text::lowerUnicode(s.name) == low);
    };

    const auto it = std::find_if(m_all->items.begin(), m_all->items.end(), is);
    return { "", it == m_all->items.end() ? std::nullopt : std::optional(*it) };
}

std::string SystemServices::act(ServiceOp op, const std::string& name)
{
    const Found f = find(name);

    if (!f.trouble.empty())
    {
        return f.trouble;
    }

    if (!f.service)
    {
        return "no-service";
    }

    if (!f.service->fixed.empty())
    {
        return f.service->fixed;
    }

    m_all.reset();
    return m_machine->act(op, f.service->name);
}

std::string SystemServices::forbid(const std::string& name)
{
    const Found f = find(name);

    if (!f.service)
    {
        return f.trouble.empty() ? "no-service" : f.trouble;
    }

    if (!f.service->fixed.empty())
    {
        return f.service->fixed;
    }

    m_all.reset();
    return m_machine->forbid(f.service->name);
}

std::string SystemServices::bring(const std::string& name, bool wanted, AtStart start)
{
    const Found f = find(name);

    if (!f.service)
    {
        return f.trouble.empty() ? "no-service" : f.trouble;
    }

    // First whether it starts with the system: one that is kept running by the system would come back after a stop.
    if (start != f.service->atStart && f.service->atStart != AtStart::Fixed &&
        (start == AtStart::On || start == AtStart::Off))
    {
        if (const std::string why = act(start == AtStart::On ? ServiceOp::Enable : ServiceOp::Disable, name);
            !why.empty())
        {
            return why;
        }
    }

    const Found now = find(name);

    if (!now.service)
    {
        return now.trouble.empty() ? "no-service" : now.trouble;
    }

    return up(*now.service) == wanted ? "" : act(wanted ? ServiceOp::Start : ServiceOp::Stop, name);
}

namespace
{

const char* word(AtStart a)
{
    return a == AtStart::On ? "on" : a == AtStart::Off ? "off" : a == AtStart::Fixed ? "fixed" : "unknown";
}

}

SystemPart::Seen ServicePart::look(const SystemItem& item)
{
    const auto f = m_services->find(item.service);

    if (!f.trouble.empty())
    {
        return { { f.trouble == "unsupported" ? Is::Impossible : Is::Unknown, f.trouble }, {} };
    }

    if (!f.service)
    {
        return { item.running ? SystemState{ Is::Impossible, "no-service" } : SystemState{ Is::InPlace, "" }, {} };
    }

    const Service& s = *f.service;
    const Json now = Json().set("up", SystemServices::up(s)).set("start", s.forbidden ? "forbidden" : word(s.atStart));

    if (!s.fixed.empty())
    {
        return { { Is::Impossible, s.fixed }, now };
    }

    if (s.state == ServiceState::Unknown || s.state == ServiceState::Busy || s.atStart == AtStart::Unknown)
    {
        return { { Is::Unknown, s.state == ServiceState::Busy ? "busy" : "not-told" }, now };
    }

    const bool starts = s.atStart == AtStart::Fixed || (s.atStart == AtStart::On) == item.running;
    return { { starts && SystemServices::up(s) == item.running ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done ServicePart::apply(const SystemItem& item, const Json&)
{
    const std::string why = m_services->bring(item.service, item.running, item.running ? AtStart::On : AtStart::Off);
    return { why.empty(), why };
}

SystemPart::Done ServicePart::restore(const SystemItem& item, const Json& before)
{
    if (!before.isObject())
    {
        return {}; // it was not there
    }

    const std::string& start = before["start"].asString();
    std::string why = m_services->bring(item.service, before["up"].asBool(),
                                        start == "on"                            ? AtStart::On
                                        : start == "off" || start == "forbidden" ? AtStart::Off
                                                                                 : AtStart::Fixed);

    if (why.empty() && start == "forbidden")
    {
        why = m_services->forbid(item.service);
    }

    return { why.empty() || why == "no-service", why };
}

// ---- files --------------------------------------------------------------------------------------------------------------------------

namespace
{

struct Access
{
    static constexpr const char *kAdmins = "D:P(A;;FA;;;SY)(A;;FA;;;BA)",
                                *kEveryone = "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;GRGX;;;BU)";
#ifdef _WIN32
    static constexpr bool kWindows = true;
#else
    static constexpr bool kWindows = false;
#endif
    static Json json(const Files::Rights& r)
    {
        return Json().set("mode", r.mode).set("owner", r.owner).set("group", r.group).set("label", r.label);
    }

    static Files::Rights of(const Json& o)
    {
        return { int(o["mode"].asInt(-1)), o["owner"].asInt(-1), o["group"].asInt(-1), o["label"].asString() };
    }

    static std::string list(const std::string& sddl)
    {
        const std::size_t at = sddl.find("D:");
        return at == std::string::npos ? "" : sddl.substr(at);
    }

    // The ones a file has, made to fit who may read it. Of a new one: root's, for everyone to read.
    static Files::Rights wanted(Readers who, const Json& now)
    {
        Files::Rights r = of(now);

        if (kWindows)
        {
            if (who != Readers::AsItIs)
            {
                r.label = who == Readers::Admins ? kAdmins : kEveryone;
            }

            return r;
        }

        if (r.mode < 0)
        {
            r.mode = 0644;
        }

        if (who == Readers::Everyone)
        {
            r.mode |= 0444;
        }

        if (who == Readers::Admins)
        {
            r.mode = 0600;
            r.owner = r.group = Files::guarded() ? 0 : -1;
        }

        return r;
    }

    static bool fits(Readers who, const Json& now)
    {
        if (who == Readers::AsItIs)
        {
            return true;
        }

        const Files::Rights is = of(now), be = wanted(who, now);

        // Windows writes an access list its own way, so ours is known by what was asked for: SYSTEM, administrators and, or not, everyone else.
        if (kWindows)
        {
            return Text::contains(list(is.label), "D:P") &&
                   Text::contains(list(is.label), ";;;BU)") == (who == Readers::Everyone);
        }

        return who == Readers::Everyone ? (is.mode & 0444) == 0444
                                        : (is.mode & 077) == 0 && (be.owner < 0 || is.owner == be.owner);
    }
};

// What went wrong with a file, without its path.
std::string reasonOf(const std::string& why)
{
    static constexpr std::pair<const char*, const char*> kKnown[] =
    {
        {
            "read-only",
            "read-only"
        },
        {
            "not writable",
            "read-only"
        },
        {
            "is a link",
            "a-link"
        },
        {
            "ermission",
            "permission"
        },
        {
            "not permitted",
            "permission"
        },
        {
            "larger than",
            "too-large"
        }
    };

    const auto it = std::find_if(std::begin(kKnown), std::end(kKnown),
                                 [&](const auto& k)
                                 {
                                     return Text::contains(why, k.first);
                                 });
    return why.empty() ? "" : it == std::end(kKnown) ? "failed" : it->second;
}

std::string hash(std::string_view text)
{
    return base::Crypto::sha256Hex(text);
}

} // namespace

// By its real place, whatever links lead there. Names are enough for what is ours in folders of the system: services, sudo rules, programs.
bool FilePart::updrafts(const std::string& path) const
{
    std::error_code ec;
    const auto real = std::filesystem::weakly_canonical(Fs::path(path), ec);

    if (ec)
    {
        return true;
    }

    for (const auto& p : real)
    {
        if (const std::string low = Text::lowerUnicode(Fs::utf8(p));
            low.starts_with("updraft") || low.starts_with("com.updraft"))
        {
            return true;
        }
    }

    return std::any_of(m_own.begin(), m_own.end(),
                       [&](const std::string& own)
                       {
                           return bundle::OwnFile::under(Fs::utf8(real), own);
                       });
}

SystemPart::Seen FilePart::look(const SystemItem& item)
{
    if (updrafts(item.path))
    {
        return { { Is::Impossible, "own-file" }, {} };
    }

    if (Files::isLink(item.path))
    {
        return { { Is::Impossible, "a-link" }, {} };
    }

    if (!Files::existsAny(item.path))
    {
        return { { Is::Differs, "" }, {} };
    }

    if (!Files::isFile(item.path))
    {
        return { { Is::Impossible, "no-file" }, {} };
    }

    std::string text, why;
    Files::Rights rights;

    std::error_code ec;
    if (std::filesystem::file_size(Fs::path(item.path), ec) > std::uintmax_t(kMost) && !ec)
    {
        return { { Is::Impossible, "too-large" }, {} };
    }

    if (!Files::readFileLimited(item.path, kMost, &text, &why) || !Files::rightsOf(item.path, &rights, &why))
    {
        return { { Is::Unknown, reasonOf(why) }, {} };
    }

    const Json now = Access::json(rights).set("sha256", hash(text));
    return { { text == item.text && Access::fits(item.readers, now) ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done FilePart::keep(const SystemItem& item, const Json& now)
{
    if (!now.isObject())
    {
        return {};
    }

    std::string text, why;

    if (!Files::readFileLimited(item.path, kMost, &text, &why))
    {
        return { false, reasonOf(why) };
    }

    if (hash(text) != now["sha256"].asString())
    {
        return { false, "busy" }; // it changed this moment
    }

    if (!base::TrustedPath::makePrivateDir(m_store, 0700, &why))
    {
        return { false, "not-written-down" };
    }

    const std::string file = m_store + "/" + now["sha256"].asString();
    const bool ok = Fs::writeFileAtomic(file, text, Fs::Access::Private) && Files::syncFile(file, nullptr);
    return { ok, ok ? "" : "not-written-down" };
}

std::string FilePart::restart(const std::string& service)
{
    return service.empty() ? "" : m_services->act(ServiceOp::Restart, service);
}

std::string FilePart::putBack(const std::string& path, const Json& before)
{
    if (!before.isObject())
    {
        return Files::removeFileOrLink(path) || !Files::existsAny(path) ? "" : "it can't be removed";
    }

    std::string text, why;
    const std::string& sha = before["sha256"].asString();

    if (sha.size() != 64 || sha.find_first_not_of("0123456789abcdef") != std::string::npos)
    {
        return "the file from before is not known";
    }

    if (!Files::readFileLimited(m_store + "/" + sha, kMost, &text, &why))
    {
        return "the file from before can't be read";
    }

    if (hash(text) != sha)
    {
        return "the file from before is damaged";
    }

    return Files::replaceFile(path, text, Access::of(before), &why) ? "" : reasonOf(why);
}

SystemPart::Done FilePart::apply(const SystemItem& item, const Json& now)
{
    std::string why;

    if (!Files::ensureParent(item.path, &why) ||
        !Files::replaceFile(item.path, item.text, Access::wanted(item.readers, now), &why))
    {
        return { false, reasonOf(why) };
    }

    if (now["sha256"].asString() == hash(item.text))
    {
        return {}; // only who may read it changed
    }

    why = restart(item.service);

    if (why.empty())
    {
        return {};
    }

    // The service doesn't come up with this file, so it gets the one it came up with.
    const std::string back = putBack(item.path, now);
    restart(item.service);
    return { false, back.empty() ? "restart: " + why : back };
}

SystemPart::Done FilePart::restore(const SystemItem& item, const Json& before)
{
    if (const std::string why = putBack(item.path, before); !why.empty())
    {
        return { false, why };
    }

    const std::string why = restart(item.service);
    return { true, why.empty() ? "" : "restart: " + why };
}

void FilePart::tidy(const std::vector<Json>& kept)
{
    std::set<std::string> needed;

    for (const Json& j : kept)
    {
        needed.insert(j["sha256"].asString());
    }

    bool ok = false;

    if (!Files::isDir(m_store))
    {
        return;
    }

    for (const std::string& name : Files::list(m_store, &ok))
    {
        if (!needed.contains(name))
        {
            Files::removeFileOrLink(m_store + "/" + name);
        }
    }
}

} // namespace updraft::agent
