#include "updraft/legacy/SystemSettings.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"

#include <algorithm>
#include <charconv>
#include <set>

namespace updraft::legacy
{

using base::Crypto;
using base::Json;
using base::Text;
using Is = SystemState::Is;
using Kind = SystemItem::Kind;
using Service = SystemAccess::Service;

bool SystemSettings::possible(std::string_view path, const Host& host)
{
    const SystemAccess* a = host.system();

    if (!a)
    {
        return false;
    }

    if (path == "system.services")
    {
        return a->services();
    }

    if (path == "system.registry")
    {
        return a->registry() != nullptr;
    }

    return path == "system.apply" || path == "system.files";
}

SystemKeeper::Parts SystemSettings::parts(Host& host, const std::string& folder)
{
    SystemKeeper::Parts all;
    const SystemAccess* a = host.system();

    if (!a)
    {
        return all;
    }

    all[Kind::File] = std::make_shared<FileSettings>(host, *a, folder);

    if (a->services())
    {
        all[Kind::Service] = std::make_shared<ServiceSettings>(*a);
    }

    if (Registry* r = a->registry())
    {
        all[Kind::Registry] = std::make_shared<RegistrySettings>(*r, host.charset());
    }

    return all;
}

// ---- services ---------------------------------------------------------------------------------------------------------------------------

SystemPart::Seen ServiceSettings::look(const SystemItem& item)
{
    const Service s = m_access.service(item.service);

    if (!s.trouble.empty())
    {
        return { { Is::Unknown, s.trouble }, {} };
    }

    if (!s.there)
    {
        return { item.running ? SystemState{ Is::Impossible, "no-service" } : SystemState{ Is::InPlace, "" }, {} };
    }

    const Json now = Json().set("up", s.up).set("start", s.start);

    if (!s.fixed.empty())
    {
        return { { Is::Impossible, s.fixed }, now };
    }

    if (s.busy)
    {
        return { { Is::Unknown, "busy" }, now };
    }

    const bool starts = s.start < Service::kAutomatic || (s.start == Service::kAutomatic) == item.running;
    return { { starts && s.up == item.running ? Is::InPlace : Is::Differs, "" }, now };
}

// One that is disabled can't be started, so how it starts comes first; one that runs although it is disabled is disabled last.
std::string ServiceSettings::bring(const std::string& name, bool up, int start) const
{
    const Service s = m_access.service(name);

    if (!s.trouble.empty() || !s.there)
    {
        return s.there ? s.trouble : "no-service";
    }

    if (!s.fixed.empty())
    {
        return s.fixed;
    }

    const int first = up && !s.up && start == Service::kDisabled ? Service::kByHand : start;
    std::string why;

    if (first >= Service::kAutomatic && first != s.start)
    {
        why = m_access.setStart(name, first);
    }

    if (why.empty() && up != s.up)
    {
        why = m_access.run(name, up);
    }

    return why.empty() && first != start ? m_access.setStart(name, start) : why;
}

SystemPart::Done ServiceSettings::apply(const SystemItem& item, const Json& now)
{
    const int start = int(now["start"].asInt(Service::kByHand));
    // As the agent: off is started by hand only, and one that is disabled stays so.
    const std::string why =
        bring(item.service, item.running, item.running ? Service::kAutomatic : std::max(start, Service::kByHand));
    return { why.empty(), why };
}

SystemPart::Done ServiceSettings::restore(const SystemItem& item, const Json& before)
{
    if (!before.isObject())
    {
        return {}; // it was not there
    }

    const std::string why = bring(item.service, before["up"].asBool(), int(before["start"].asInt()));
    return { why.empty() || why == "no-service", why };
}

// ---- registry values --------------------------------------------------------------------------------------------------------------------

std::string RegistrySettings::key(const SystemItem& item) const
{
    return "HKLM\\" + native(item.path);
}

RegValue RegistrySettings::wanted(const SystemItem& item) const
{
    constexpr std::uint32_t kMulti = 7;

    if (item.type == "dword" || item.type == "qword")
    {
        std::uint64_t n = 0;
        std::from_chars(item.text.data(), item.text.data() + item.text.size(), n);
        return RegValue::number(n, item.type == "qword");
    }

    if (item.type != "multi")
    {
        return RegValue::text(native(item.text), item.type == "expand");
    }

    RegValue v
    {
        kMulti,
        {}
    };

    for (const std::string& line : Text::split(native(item.text), '\n'))
    {
        if (!line.empty())
        {
            v.bytes += line + '\0';
        }
    }

    v.bytes += '\0';
    return v;
}

SystemPart::Seen RegistrySettings::look(const SystemItem& item)
{
    const RegValue be = wanted(item);
    const auto is = m_registry.read(key(item), native(item.key));
    const Json now = is ? Json().set("type", std::int64_t(is->type)).set("bytes", Crypto::toBase64(is->bytes)) : Json();
    // Some programs write a text without the zero at its end.
    const bool text = be.type == RegValue::kText || be.type == RegValue::kExpand;
    const bool same = is && is->type == be.type && (text ? is->shown() == be.shown() : is->bytes == be.bytes);
    return { { same ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done RegistrySettings::apply(const SystemItem& item, const Json&)
{
    const bool ok = m_registry.write(key(item), native(item.key), wanted(item));
    return { ok, ok ? "" : "failed" };
}

SystemPart::Done RegistrySettings::restore(const SystemItem& item, const Json& before)
{
    const std::string where = key(item), name = native(item.key);

    if (!before.isObject())
    {
        const bool gone = !m_registry.read(where, name) || m_registry.remove(where, name);
        return { gone, gone ? "" : "failed" };
    }

    const auto bytes = Crypto::fromBase64Up(before["bytes"].asString(), 2 << 20);
    const bool ok = bytes && m_registry.write(where, name, { std::uint32_t(before["type"].asInt()), *bytes });
    return { ok, ok ? "" : "failed" };
}

// ---- files ------------------------------------------------------------------------------------------------------------------------------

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

    const std::string own = low(m_host.realPath(m_folder)) + "/",
                      real = low(m_host.realPath(path.substr(0, path.find_last_of("/\\")))) + "/";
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
    Computer* c = m_host.computer();

    if (path.empty() || !c)
    {
        return { { Is::Impossible, "unsupported" }, {} };
    }

    if (updrafts(path))
    {
        return { { Is::Impossible, "own-file" }, {} };
    }

    const auto kind = c->kind(path);

    if (kind == Computer::Kind::Link || c->misled(path, false))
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
    Computer* c = m_host.computer();

    if (!m_access.guarded(path))
    {
        return "others-folder";
    }

    if (!before.isObject())
    {
        return c->kind(path) == Computer::Kind::None || m_host.remove(path) ? "" : "failed";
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

    const Service s = m_access.service(service);

    if (!s.trouble.empty() || !s.there)
    {
        return s.there ? s.trouble : "no-service";
    }

    if (!s.fixed.empty())
    {
        return s.fixed;
    }

    const std::string why = s.up ? m_access.run(service, false) : std::string();
    return why.empty() ? m_access.run(service, true) : why;
}

SystemPart::Done FileSettings::apply(const SystemItem& item, const Json& now)
{
    const std::string path = native(item.path),
                      had = Crypto::fromBase64Up(now["rights"].asString(), 1 << 16).value_or("");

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
