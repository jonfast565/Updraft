#include "updraft/machine_care/FilePart.h"

#include "Access.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/PackagedFiles.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <map>
#include <set>
#include <utility>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;
using manage::ServiceOp;
using uds::Files;
using Is = SystemState::Is;

// What went wrong with a file, without its path.
std::string FilePart::reasonOf(const std::string& why)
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

    const auto matches = [&](const auto& k)
    {
        return Text::contains(why, k.first);
    };

    const auto it = std::find_if(std::begin(kKnown), std::end(kKnown), matches);

    return why.empty() ? "" : it == std::end(kKnown) ? "failed" : it->second;
}

std::string FilePart::hash(std::string_view text)
{
    return base::Crypto::sha256Hex(text);
}

// By its real place, whatever links lead there. Names are enough for what is ours in folders of the system: services,
// sudo rules, programs.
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

    const auto matches = [&](const std::string& own)
    {
        return bundle::OwnFile::under(Fs::utf8(real), own);
    };

    return std::ranges::any_of(m_own, matches);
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

    std::string text;
    std::string why;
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

    if (text == item.text && Access::fits(item.readers, now))
    {
        return { { Is::InPlace, "" }, now };
    }

    uds::PackagedFiles packaged = uds::PackagedFiles::ofThisSystem();
    if (const auto package = packaged.keeper(item.path, uds::PackagedFiles::Change::Edit))
    {
        return { { Is::Impossible, "of-package: " + (package->empty() ? "?" : *package) }, {} };
    }

    return { { Is::Differs, "" }, now };
}

SystemPart::Done FilePart::keep(const SystemItem& item, const Json& now)
{
    if (!now.isObject())
    {
        return {};
    }

    std::string text;
    std::string why;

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

    std::string text;
    std::string why;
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
