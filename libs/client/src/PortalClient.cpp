#include "updraft/client/PortalClient.h"

#include "updraft/base/Crypto.h"
#include "updraft/ipc/Client.h"
#include "updraft/model/SoftwareIcon.h"

#include <algorithm>

namespace updraft::client
{

using base::Json;

PortalClient::PortalClient(io::Reactor& reactor, const std::vector<std::string>& agentNames)
    : m_reactor(reactor),
      m_timer(reactor)
{
    for (const std::string& name : agentNames)
    {
        m_names.push_back(ipc::Client::portalName(name));
    }

    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        tick();
    };

    m_timer.setCallback(callback);
}

PortalClient::~PortalClient() = default;

void PortalClient::start()
{
    m_timer.start(m_every);
    tick();
}

void PortalClient::tick()
{
    if (m_ipc)
    {
        return;
    }

    if (connect())
    {
        return refresh();
    }

    if (!std::exchange(m_tried, true) && m_listener.changed)
    {
        m_listener.changed(); // now it is known that there is none
    }
}

bool PortalClient::connect()
{
    for (const std::string& name : m_names)
    {
        auto ipc = std::make_unique<ipc::AsyncClient>(m_reactor);

        if (!ipc->connect(name, nullptr))
        {
            continue; // nothing there, or someone who may not be (ipc::ServerCheck)
        }

        const auto onEvent = [this](const std::string& what, const Json& p)
        {
            event(what, p);
        };

        ipc->onEvent(onEvent);

        auto onClosed = [this, alive = std::weak_ptr<bool>(m_alive)]
        {
            auto path = [this, alive]
            {
                if (!alive.expired())
                {
                    lost();
                }
            };

            m_reactor.post(std::move(path));
        };

        ipc->onClosed(std::move(onClosed));
        m_ipc = std::move(ipc);
        return true;
    }

    return false;
}

void PortalClient::lost()
{
    m_ipc.reset();
    m_loaded = m_reading = m_again = m_asking = m_checking = false;
    m_progress.clear();
    m_details.clear();
    m_coming.clear();

    const std::deque<std::string> icons = std::exchange(m_icons, {});

    if (m_listener.changed)
    {
        m_listener.changed();
    }

    for (const std::string& icon : icons)
    {
        if (m_listener.icon)
        {
            m_listener.icon(icon, {});
        }
    }
}

void PortalClient::call(const std::string& method, const Json& params, std::function<void(const ipc::Reply&)> then)
{
    if (!m_ipc)
    {
        return then(ipc::Reply::fail("not connected to the update agent"));
    }

    auto onAnswer = [alive = std::weak_ptr<bool>(m_alive), then = std::move(then)](const ipc::Reply& r)
    {
        if (!alive.expired())
        {
            then(r);
        }
    };

    m_ipc->call(method, params, std::move(onAnswer));
}

void PortalClient::event(const std::string& name, const Json& p)
{
    if (name == "portalChanged")
    {
        return refresh();
    }

    if (name == "portalChecking")
    {
        m_checking = p["on"].asBool();

        if (m_listener.changed)
        {
            m_listener.changed();
        }

        return;
    }

    if (name == "portalProgress")
    {
        const std::string id = p["id"].asString();

        m_progress[id] = { p["phase"].asString(), p["progress"].asNumber(-1), p["remaining"].asNumber(-1) };

        if (m_listener.progress)
        {
            m_listener.progress(id);
        }
    }

    if (!name.starts_with("portal"))
    {
        if (m_listener.other)
        {
            m_listener.other(name);
        }

        return;
    }

    const std::string icon = p["icon"].asString();

    if (name != "portalIcon" || m_coming.erase(icon) == 0)
    {
        return;
    }

    if (p["ok"].asBool())
    {
        m_icons.push_back(icon);
    }
    else if (m_listener.icon)
    {
        m_listener.icon(icon, {});
    }

    nextIcon();
}

void PortalClient::refresh()
{
    if (!m_ipc)
    {
        return;
    }

    if (m_reading)
    {
        m_again = true;
        return;
    }

    m_reading = true;
    read(0);
}

void PortalClient::read(std::size_t offset)
{
    auto then = [this, offset](const ipc::Reply& r)
    {
        if (!r.error.empty())
        {
            return done(r.error);
        }

        part(offset, r.result);
    };

    call("portal", Json().set("offset", double(offset)), std::move(then));
}

std::vector<Json> PortalClient::list(const Json& array)
{
    std::vector<Json> all;

    for (const Json& j : array.array())
    {
        all.push_back(j);
    }

    return all;
}

// A long catalogue comes in parts. When it changed meanwhile, parts of two would be mixed: it is read again.
void PortalClient::part(std::size_t offset, const Json& p)
{
    const std::int64_t serial = p["serial"].asInt(-1);
    const std::int64_t total = p["total"].asInt();

    if (offset == 0)
    {
        m_newPackages.clear();
        m_newSerial = serial;
        m_newTotal = total;
        m_newEnabled = p["enabled"].asBool();
        m_newExpired = p["expired"].asBool();
        m_newCategories = list(p["categories"]);
        m_newCollections = list(p["collections"]);
    }

    if (serial != m_newSerial || total != m_newTotal)
    {
        m_again = true;
        return done({});
    }

    for (const Json& one : p["packages"].array())
    {
        m_newPackages.push_back(one);
    }

    const std::int64_t next = p["next"].asInt();
    if (next > std::int64_t(offset))
    {
        return read(std::size_t(next));
    }

    m_packages = std::move(m_newPackages);
    m_categories = std::move(m_newCategories);
    m_collections = std::move(m_newCollections);
    m_offers = m_newEnabled && (m_newSerial >= 0 || !m_packages.empty());
    m_expired = m_newExpired;
    m_at.clear();

    for (std::size_t i = 0; i < m_packages.size(); ++i)
    {
        m_at[m_packages[i]["id"].asString()] = i;
    }

    const auto matches = [this](const auto& one)
    {
        const Json* json = package(one.first);

        return !json || (*json)["state"].asString() != "working";
    };

    std::erase_if(m_progress, matches);
    m_loaded = true;
    done({});
}

void PortalClient::done(const std::string& problem)
{
    m_reading = false;
    m_problem = problem;

    if (m_listener.changed)
    {
        m_listener.changed();
    }

    if (std::exchange(m_again, false))
    {
        refresh();
    }
}

const Json* PortalClient::package(const std::string& id) const
{
    const auto it = m_at.find(id);

    return it == m_at.end() ? nullptr : &m_packages[it->second];
}

std::optional<PortalClient::Progress> PortalClient::progress(const std::string& id) const
{
    const auto it = m_progress.find(id);

    return it == m_progress.end() ? std::nullopt : std::optional(it->second);
}

Json PortalClient::detailsOf(const std::string& id) const
{
    const auto it = m_details.find(id);

    return it == m_details.end() ? Json() : it->second;
}

void PortalClient::loadDetails(const std::string& id)
{
    const auto keepDetails = [this, id](const ipc::Reply& r)
    {
        if (!r.error.empty())
        {
            m_details.erase(id);
        }
        else
        {
            m_details[id] = r.result;
        }

        if (m_listener.details)
        {
            m_listener.details(id);
        }
    };

    call("portalPackage", Json().set("id", id), keepDetails);
}

void PortalClient::checkNow()
{
    const auto then = [](const ipc::Reply&) {};

    call("checkNow", Json(Json::Object{}), then);
}

void PortalClient::ask(const char* verb, const char* method, const std::string& id, const std::string& note)
{
    Json json = Json().set("id", id);

    if (!note.empty())
    {
        json.set("note", note);
    }

    auto then = [this, verb = std::string(verb), id](const ipc::Reply& r)
    {
        if (m_listener.answered)
        {
            m_listener.answered(verb, id, r.error);
        }

        refresh();
    };

    call(method, json, std::move(then));
}

void PortalClient::wantIcon(const std::string& icon)
{
    if (m_coming.contains(icon) || std::ranges::find(m_icons, icon) != m_icons.end())
    {
        return;
    }

    m_icons.push_back(icon);
    nextIcon();
}

void PortalClient::nextIcon()
{
    if (m_asking || m_icons.empty() || !m_ipc)
    {
        return;
    }

    m_asking = true;

    const std::string icon = m_icons.front();

    const auto takeIcon = [this, icon](const ipc::Reply& r)
    {
        gotIcon(icon, r);
    };

    call("portalIcon", Json().set("icon", icon), takeIcon);
}

void PortalClient::gotIcon(const std::string& icon, const ipc::Reply& r)
{
    m_asking = false;
    std::erase(m_icons, icon);

    if (r.error.empty() && r.result["coming"].asBool())
    {
        m_coming.insert(icon);
    }
    else if (m_listener.icon)
    {
        const auto png = base::Crypto::fromBase64Up(r.result["png"].asString(), SoftwareIcon::kMaxPng);

        m_listener.icon(icon, png && SoftwareIcon::is(*png, icon, false) ? *png : std::string());
    }

    nextIcon();
}

} // namespace updraft::client
