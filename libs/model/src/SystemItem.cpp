#include "updraft/model/SystemItem.h"

#include "ItemTables.h"
#include "List.h"
#include "Ready.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Text;

std::string SystemItem::id() const
{
    for (const List& l : ItemTables::kLists)
    {
        if (l.kind == kind)
        {
            return std::string(l.prefix) + ":" + name;
        }
    }

    return name;
}

Json SystemItem::wanted() const
{
    switch (kind)
    {
    case Kind::Firewall:
    case Kind::Updates:
        return true;
    case Kind::ScreenLock:
        return minutes;
    case Kind::Service:
        return Json().set("service", service).set("running", running);
    case Kind::File:
        return Json().set("path", path).set("text", text).set("readers", int(readers)).set("restart", service);
    case Kind::Registry:
    case Kind::Preference:
        return Json().set("path", path).set("key", key).set("type", type).set("text", text);
    }

    return {};
}

std::string SystemItem::about() const
{
    const bool windows = system == "windows";
    const std::string one = windows             ? Text::lowerUnicode(Text::replaceAll(path, "/", "\\"))
                            : system == "macos" ? Text::lowerUnicode(path)
                                                : path;
    const std::string what = kind == Kind::Service ? (windows ? Text::lowerUnicode(service) : service) : one;

    return std::to_string(int(kind)) + "\n" + system + "\n" + what + "\n" + (windows ? Text::lowerUnicode(key) : key);
}

std::optional<SystemItem> SystemItem::of(const std::string& id, const Json& w, const std::string& system)
{
    SystemItem item;
    item.system = system;
    const std::size_t colon = id.find(':');
    item.name = colon == std::string::npos ? id : id.substr(colon + 1);

    if (colon == std::string::npos)
    {
        const auto matches = [&](const Ready& r)
        {
            return id == r.name;
        };

        const auto ready = std::find_if(ItemTables::kReady.begin(), ItemTables::kReady.end(), matches);

        if (ready == ItemTables::kReady.end())
        {
            return std::nullopt;
        }

        item.kind = ready->kind;
        item.minutes = int(w.asInt());
        return item;
    }

    const auto hasSubstr = [&](const List& l)
    {
        return id.substr(0, colon) == l.prefix;
    };

    const auto list = std::find_if(ItemTables::kLists.begin(), ItemTables::kLists.end(), hasSubstr);

    if (list == ItemTables::kLists.end() || !w.isObject())
    {
        return std::nullopt;
    }

    item.kind = list->kind;
    item.path = w["path"].asString();
    item.key = w["key"].asString();
    item.type = w["type"].asString();
    item.text = w["text"].asString();
    item.service = item.kind == Kind::File ? w["restart"].asString() : w["service"].asString();
    item.running = w["running"].asBool();
    item.readers = Readers(std::clamp<std::int64_t>(w["readers"].asInt(), 0, 2));
    return item;
}

} // namespace updraft
