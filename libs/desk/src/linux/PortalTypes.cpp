#include "PortalTypes.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::desk
{

using base::Json;

Permissions PortalFacts::permissions() const
{
    Permissions p;

    if (castVersion == 0)
    {
        p.view = "unsupported: this desktop's portal does not offer screen sharing";
    }
    else if (!(sources & Monitor))
    {
        p.view = "unsupported: this desktop's portal cannot share a whole screen";
    }

    if (!p.view.empty())
    {
        p.control = p.view;
    }
    else if (remoteVersion == 0)
    {
        p.control = "unsupported: this desktop's portal offers screen sharing only, not control";
    }
    else if ((devices & (Keyboard | Pointer)) != (Keyboard | Pointer))
    {
        p.control = "unsupported: this desktop's portal does not offer both keyboard and mouse";
    }

    p.localInput = false; // Wayland tells no program about input it does not get itself
    return p;
}

std::pair<double, double> PortalStream::at(double px, double py, int pixelsWide, int pixelsHigh) const
{
    const double w = width > 0 ? width : pixelsWide, h = height > 0 ? height : pixelsHigh;
    // the far edge itself is outside the screen
    return { std::clamp(px * w, 0.0, std::max(0.0, w - 1)), std::clamp(py * h, 0.0, std::max(0.0, h - 1)) };
}

bool PortalStream::notifyInPixels(const std::string& currentDesktop)
{
    const auto names = base::Text::split(currentDesktop, ':');
    return std::find(names.begin(), names.end(), "GNOME") != names.end();
}

PortalStream PortalStream::forNotify(const std::string& currentDesktop) const
{
    PortalStream out = *this;

    if (pixelsWide > 0 && pixelsHigh > 0 && notifyInPixels(currentDesktop))
    {
        out.width = pixelsWide;
        out.height = pixelsHigh;
    }

    return out;
}

std::optional<PortalGrant> PortalGrant::read(const Json& results, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    PortalGrant g;
    const Json& streams = results["streams"];

    if (!streams.isArray() || streams.size() == 0 || streams.size() > 16)
    {
        return fail("the portal shared no screen");
    }

    for (const Json& s : streams.array())
    {
        const auto node = s[std::size_t(0)].integer();
        const Json& p = s[std::size_t(1)];

        if (!node || *node < 0 || *node > 0xFFFFFFFFLL || !p.isObject())
        {
            return fail("the portal's answer is not understood");
        }

        PortalStream out;
        out.node = std::uint32_t(*node);
        const auto pair = [&p](const char* key, double* a, double* b)
        {
            if (!p.contains(key))
            {
                return true;
            }

            const Json& v = p[key];
            *a = v[std::size_t(0)].asNumber();
            *b = v[std::size_t(1)].asNumber();
            return v.isArray() && v.size() == 2 && v[std::size_t(0)].isNumber() && v[std::size_t(1)].isNumber();
        };

        if (!pair("position", &out.x, &out.y) || !pair("size", &out.width, &out.height) || out.width < 0 ||
            out.height < 0)
        {
            return fail("the portal's answer is not understood");
        }

        out.mapping = p["mapping_id"].asString();
        g.streams.push_back(std::move(out));
    }

    g.devices = std::uint32_t(std::clamp<std::int64_t>(results["devices"].asInt(0), 0, 0xFFFFFFFFLL));
    g.restoreToken = results["restore_token"].asString();

    if (g.restoreToken.size() > 4096)
    {
        g.restoreToken.clear();
    }

    return g;
}

Json TokenStore::all() const
{
    const auto text = base::Fs::readFile(m_file, 64 * 1024);
    const auto o = text ? Json::parse(*text) : std::nullopt;
    return o && o->isObject() ? *o : Json(Json::Object{});
}

std::string TokenStore::load(Scope scope) const
{
    return all()[fleet::DesktopGrant::scopeName(scope)].asString();
}

void TokenStore::save(Scope scope, const std::string& token) const
{
    Json o = all();
    const std::string key = fleet::DesktopGrant::scopeName(scope);

    if (token.empty() && !o.erase(key))
    {
        return;
    }

    if (!token.empty())
    {
        o.set(key, token);
    }

    base::Fs::makeDirs(base::Fs::utf8(base::Fs::path(m_file).parent_path()));
    base::Fs::writeFileAtomic(m_file, o.dump() + "\n", base::Fs::Access::Private);
}

} // namespace updraft::desk
