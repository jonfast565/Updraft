#include "updraft/legacy/FileSettings.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Files.h"

#include <set>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;
using base::Text;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;
using Service = SystemAccess::Service;

std::string FileSettings::native(const std::string& path) const
{
    const std::string own = Charset::fromUtf8(path, m_host.charset());

    return Charset::toUtf8(own, m_host.charset()) == path ? m_access.real(own) : std::string();
}

// By name, also by the short one Windows makes of it, and by where it really is.
bool FileSettings::updrafts(const std::string& path) const
{
    const auto low = [](std::string s)
    {
        return Text::lower(Text::replaceAll(std::move(s), "\\", "/"));
    };

    for (const std::string& part : Text::split(low(path), '/'))
    {
        if (part.starts_with("updraf") || part.starts_with("com.updraft"))
        {
            return true;
        }
    }

    const std::string own = low(m_host.realPath(m_folder)) + "/";
    const std::string real = low(m_host.realPath(path.substr(0, path.find_last_of("/\\")))) + "/";

    return real.starts_with(own);
}

std::string FileSettings::store() const
{
    return m_host.paths().join(m_folder, "kept");
}

std::string FileSettings::kept(const std::string& sha256) const
{
    return m_host.paths().join(store(), sha256.substr(0, 8) + ".old");
}

std::optional<std::string> FileSettings::read(const std::string& path) const
{
    std::string why;
    const auto in = m_host.openLog(path);

    return in ? Files::read(*in, path, std::size_t(kMost), &why) : std::nullopt;
}

SystemPart::Seen FileSettings::look(const SystemItem& item)
{
    const std::string path = native(item.path);
    Computer* computer = m_host.computer();

    if (path.empty() || !computer)
    {
        return { { Is::Impossible, "unsupported" }, {} };
    }

    if (updrafts(path))
    {
        return { { Is::Impossible, "own-file" }, {} };
    }

    const auto kind = computer->kind(path);

    if (kind == Computer::Kind::Link || computer->misled(path, false))
    {
        return { { Is::Impossible, "a-link" }, {} };
    }

    if (!m_access.guarded(path))
    {
        return { { Is::Impossible, "others-folder" }, {} };
    }

    if (kind == Computer::Kind::Folder)
    {
        return { { Is::Impossible, "no-file" }, {} };
    }

    if (!item.service.empty() && !m_access.services())
    {
        return { { Is::Impossible, "no-restart" }, {} };
    }

    if (item.readers == SystemItem::Readers::Admins && !m_access.restricts(path))
    {
        return { { Is::Impossible, "no-rights" }, {} };
    }

    if (kind == Computer::Kind::None)
    {
        return { { Is::Differs, "" }, {} };
    }

    const auto text = read(path);

    if (!text)
    {
        return { { Is::Unknown, "failed" }, {} }; // or larger than kMost
    }

    const std::string rights = m_access.rights(path);
    const Json now = Json().set("sha256", Crypto::sha256Hex(*text)).set("rights", Crypto::toBase64(rights));

    return { { *text == item.text && m_access.fits(item.readers, rights) ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done FileSettings::keep(const SystemItem& item, const Json& now)
{
    if (!now.isObject())
    {
        return {};
    }

    const auto text = read(native(item.path));
    const std::string& sha = now["sha256"].asString();

    if (!text || Crypto::sha256Hex(*text) != sha)
    {
        return { false, "busy" }; // it changed this moment
    }

    std::string why;
    if (!m_host.makeFolder(store()) || !Files::writePrivate(m_host, kept(sha), *text, &why))
    {
        return { false, "not-written-down" };
    }

    return {};
}

// Whole beside it first, with its rights, and then in its place.
std::string FileSettings::write(const std::string& path, const std::string& text, const std::string& rights) const
{
    const std::size_t cut = path.find_last_of("/\\");
    const std::string folder = path.substr(0, cut),
                      // no name that somebody else can have taken; what is in it stays closed either way (openPrivate)
        beside = folder + path[cut] + "u" +
                 Crypto::sha256Hex(path + text + store() + std::to_string(m_host.now().time_since_epoch().count()))
                     .substr(0, 7) +
                 ".tmp";
    std::string why;

    if (!m_access.guarded(path) || (cut > 0 && !m_host.makeFolder(folder)))
    {
        return "failed";
    }

    if (!m_access.guarded(path))
    {
        return "others-folder"; // a new folder may let more people in than the one it is in
    }

    m_host.remove(beside);

    bool ok = Files::writePrivate(m_host, beside, text, &why);
    ok = ok && m_access.setRights(beside, rights) && m_access.put(beside, path);

    if (!ok)
    {
        m_host.remove(beside);
    }

    return ok ? "" : "failed";
}

std::string FileSettings::putBack(const std::string& path, const Json& before) const
{
    Computer* computer = m_host.computer();

    if (!m_access.guarded(path))
    {
        return "others-folder";
    }

    if (!before.isObject())
    {
        return computer->kind(path) == Computer::Kind::None || m_host.remove(path) ? "" : "failed";
    }

    const std::string& sha = before["sha256"].asString();
    const auto text = sha.size() == 64 ? read(kept(sha)) : std::nullopt;

    if (!text || Crypto::sha256Hex(*text) != sha)
    {
        return "the file from before is damaged";
    }

    return write(path, *text, Crypto::fromBase64Up(before["rights"].asString(), 1 << 16).value_or(""));
}

std::string FileSettings::restart(const std::string& service) const
{
    if (service.empty())
    {
        return {};
    }

    const Service otherService = m_access.service(service);

    if (!otherService.trouble.empty() || !otherService.there)
    {
        return otherService.there ? otherService.trouble : "no-service";
    }

    if (!otherService.fixed.empty())
    {
        return otherService.fixed;
    }

    const std::string why = otherService.up ? m_access.run(service, false) : std::string();

    return why.empty() ? m_access.run(service, true) : why;
}

SystemPart::Done FileSettings::apply(const SystemItem& item, const Json& now)
{
    const std::string path = native(item.path);

    const std::string had = Crypto::fromBase64Up(now["rights"].asString(), 1 << 16).value_or("");
    if (const std::string why = write(path, item.text, m_access.rightsFor(item.readers, had)); !why.empty())
    {
        return { false, why };
    }

    if (now["sha256"].asString() == Crypto::sha256Hex(item.text))
    {
        return {}; // only who may read it changed
    }

    const std::string why = restart(item.service);

    if (why.empty())
    {
        return {};
    }

    // The service doesn't come up with this file, so it gets the one it came up with.
    const std::string back = putBack(path, now);

    restart(item.service);
    return { false, back.empty() ? "restart: " + why : back };
}

SystemPart::Done FileSettings::restore(const SystemItem& item, const Json& before)
{
    const std::string path = native(item.path);

    if (path.empty())
    {
        return { false, "unsupported" };
    }

    if (const std::string why = putBack(path, before); !why.empty())
    {
        return { false, why };
    }

    const std::string why = restart(item.service);

    return { true, why.empty() ? "" : "restart: " + why };
}

void FileSettings::tidy(const std::vector<Json>& all)
{
    std::set<std::string> needed;

    for (const Json& j : all)
    {
        if (j["sha256"].asString().size() == 64)
        {
            needed.insert(Text::lower(kept(j["sha256"].asString())));
        }
    }

    for (const auto& f : m_host.list(store()))
    {
        const std::string file = m_host.paths().join(store(), f.name);
        if (needed.count(Text::lower(file)) == 0)
        {
            m_host.remove(file);
        }
    }
}

} // namespace updraft::legacy
