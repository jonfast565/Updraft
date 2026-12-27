#include "updraft/client/TrayText.h"

#include "updraft/base/ProgressText.h"
#include "updraft/base/Text.h"
#include "updraft/client/TrayState.h"

#include <cmath>

namespace updraft::client
{

using base::Json;

TrayState TrayText::stateFor(bool connected, const Json& st, const Json& products)
{
    if (!connected)
    {
        return TrayState::Offline;
    }

    if (!st["lastCheckError"].asString().empty() && st["state"].asString() == "idle")
    {
        return TrayState::Error;
    }

    if (st["paused"].asBool())
    {
        return TrayState::Paused;
    }

    if (st["state"].asString() == "working")
    {
        return TrayState::Working;
    }

    if (st["checking"].asBool())
    {
        return TrayState::Checking;
    }

    for (const Json& o : products.array())
    {
        const std::string& act = o["action"].asString();
        if (act == "upgrade" || act == "install" || act == "downgrade")
        {
            return TrayState::UpdateAvailable;
        }

        if (o.contains("pending"))
        {
            return TrayState::UpdateAvailable; // downloaded, waiting for approval
        }
    }

    return TrayState::Idle;
}

std::string TrayText::humanEta(double s)
{
    if (!(s >= 0) || std::isinf(s))
    {
        return "--";
    }

    const auto result = std::int64_t(std::ceil(s));

    if (result < 60)
    {
        return std::to_string(result) + " s";
    }

    if (result < 3600)
    {
        return std::to_string(result / 60) + " min " + std::to_string(result % 60) + " s";
    }

    return std::to_string(result / 3600) + " h " + std::to_string((result % 3600) / 60) + " min";
}

std::string TrayText::progressTimeText(const Json& p)
{
    if (!p.contains("elapsed"))
    {
        return {};
    }

    std::string text = base::ProgressText::duration(p["elapsed"].asNumber()) + " elapsed";

    const double left = p["remaining"].asNumber(-1);
    if (left >= 1)
    {
        text += " · about " + base::ProgressText::duration(left) + " left";
    }
    else if (left >= 0 && p["progress"].asNumber() >= 0.9)
    {
        text += " · almost done";
    }

    return text;
}

std::string TrayText::working(const Json& p)
{
    std::string text = "Updraft: " + p["kind"].asString() + " " + p["product"].asString() + " " +
                       p["version"].asString() + " (" + std::to_string(int(p["progress"].asNumber() * 100)) + "%)";

    if (p["of"].asInt() > 1)
    {
        text += " · " + std::to_string(p["number"].asInt()) + " of " + std::to_string(p["of"].asInt());
    }

    const bool download = p["phase"].asString() == "download";

    if (download && p.contains("rate"))
    {
        text += " · " + base::Text::bytesIec(p["rate"].asNumber()) + "/s";
    }

    const double left = p["remaining"].asNumber(-1);
    if (left >= 1)
    {
        text += " · about " + base::ProgressText::duration(left) + " left";
    }
    else if (download && p.contains("eta"))
    {
        text += " · download ETA " + humanEta(p["eta"].asNumber(-1));
    }

    return text;
}

std::string TrayText::tooltip(TrayState s, const Json& st, const Json& p)
{
    if (s == TrayState::Idle && st["nothingPublished"].asBool())
    {
        return "Updraft: nothing published yet";
    }

    switch (s)
    {
    case TrayState::Offline:
        return "Updraft: update agent not running";
    case TrayState::Idle:
        return "Updraft: up to date";
    case TrayState::Checking:
        return "Updraft: checking for updates…";
    case TrayState::Paused:
        return "Updraft: updates paused";
    case TrayState::UpdateAvailable:
        return "Updraft: updates available";
    case TrayState::Error:
        return "Updraft: " + st["lastCheckError"].asString();
    case TrayState::Working:
        return working(p);
    }

    return {};
}

} // namespace updraft::client
