#include "Journal.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace updraft::legacy
{

using base::Json;

std::string Journal::path(const char* kind, int n) const
{
    char name[24];

    std::snprintf(name, sizeof name, "%s%06d", kind, n);
    return m_folder + "/" + name;
}

int Journal::count() const
{
    int n = 0;

    while (m_ground.there(path("u", n)))
    {
        ++n;
    }

    return n;
}

bool Journal::begin(std::string* why)
{
    m_records = m_backups = 0;

    if (m_ground.makeFolder(m_folder) && count() == 0 && !m_ground.there(kept()))
    {
        return true;
    }

    *why = "Cannot use " + m_folder;

    return false;
}

bool Journal::record(Json::Array undo, std::string* why)
{
    if (undo.empty())
    {
        return true;
    }

    // under another name first: a record is whole or not there
    const std::string to = path("u", m_records);
    const std::string half = m_folder + "/half";

    m_ground.remove(half);

    if (!m_ground.write(half, Json(std::move(undo)).dump(), why))
    {
        return false;
    }

    if (!m_ground.rename(half, to))
    {
        *why = "cannot write " + to;

        return false;
    }

    ++m_records;
    return true;
}

std::string Journal::backup()
{
    while (m_ground.there(path("b", m_backups)))
    {
        ++m_backups; // an earlier one can still be in use: a program replaced while it ran
    }

    return path("b", m_backups++);
}

Json Journal::value(const std::string& key, const std::string& name, const std::optional<RegValue>& before)
{
    Json json = Json().set("k", before ? "reg" : "newreg").set("p", key).set("n", name);

    if (before)
    {
        json.set("t", std::int64_t(before->type)).set("v", base::Crypto::toHex(before->bytes));
    }

    return json;
}

std::string Journal::bytes(const std::string& hex)
{
    std::string out;

    for (std::size_t i = 0; i + 1 < hex.size(); i += 2)
    {
        out += char(std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16));
    }

    return out;
}

bool Journal::undoRegistry(const std::string& kind, const Json& item)
{
    Registry* registry = m_ground.computer.registry();
    const std::string& key = item["p"].asString();
    const std::string& name = item["n"].asString();

    if (!registry)
    {
        return false;
    }

    if (kind == "key")
    {
        return registry->create(key);
    }

    if (kind == "newkey")
    {
        return !registry->exists(key) || !registry->names(key).empty() || !registry->keys(key).empty() ||
               registry->removeKey(key);
    }

    if (kind == "newreg")
    {
        return !registry->read(key, name) || registry->remove(key, name);
    }

    return registry->write(key, name, { std::uint32_t(item["t"].integer().value_or(0)), bytes(item["v"].asString()) });
}

// Each may have been done, half done or not at all.
std::string Journal::undo(const Json& item)
{
    using Kind = Ground::Kind;
    const std::string& text = item["k"].asString();
    const std::string& otherText = item["p"].asString();
    const std::string& nextText = item["b"].asString();
    bool ok = true;

    if (text == "file" && m_ground.there(nextText))
    {
        ok = (!m_ground.there(otherText) || m_ground.remove(otherText)) &&
             m_ground.makeFolder(Ground::folderOf(otherText)) && m_ground.move(nextText, otherText);
    }
    else if (text == "new")
    {
        ok = !m_ground.there(otherText) || m_ground.kind(otherText) == Kind::Folder || m_ground.remove(otherText);
    }
    else if (text == "newdir" && m_ground.kind(otherText) == Kind::Folder)
    {
        m_ground.removeFolder(otherText); // what is not empty holds something of somebody else's
    }
    else if (text == "dir")
    {
        ok = m_ground.makeFolder(otherText);
    }
    else if (text == "move" && m_ground.there(nextText) && !m_ground.there(otherText))
    {
        ok = m_ground.move(nextText, otherText);
    }
    else if (text == "mode" && m_ground.there(otherText))
    {
        ok = m_ground.setMode(otherText, int(item["m"].integer().value_or(0644)));
    }
    else if (text == "reg" || text == "newreg" || text == "key" || text == "newkey")
    {
        ok = undoRegistry(text, item);
    }

    return ok ? std::string() : otherText;
}

std::string Journal::putBack()
{
    std::vector<std::string> failed;

    for (int n = count(); n-- > 0;)
    {
        std::string why;
        const auto text = m_ground.read(path("u", n), &why);
        const auto items = text ? Json::parse(*text) : std::nullopt;

        if (!items)
        {
            return "The record of what was changed cannot be read";
        }

        undoAll(*items, &failed);

        if (!failed.empty())
        {
            break; // kept, to be tried again: a file may be in use
        }

        m_ground.remove(path("u", n));
    }

    if (!failed.empty())
    {
        return "Could not put back " + failed.front();
    }

    clear();
    return {};
}

void Journal::undoAll(const Json& items, std::vector<std::string>* failed)
{
    const auto& all = items.array();
    for (auto i = all.rbegin(); i != all.rend(); ++i)
    {
        if (const std::string trouble = undo(*i); !trouble.empty())
        {
            failed->push_back(trouble);
        }
    }
}

void Journal::clear()
{
    const auto names = m_ground.kind(m_folder) == Ground::Kind::Folder ? m_ground.list(m_folder) : std::nullopt;

    if (!names)
    {
        return;
    }

    for (const std::string& n : *names)
    {
        if (n != "kept")
        {
            m_ground.remove(m_folder + "/" + n);
        }
    }

    if (count() == 0) // a record without the mark would undo at the next start what counts
    {
        m_ground.remove(kept());
    }
}

bool Journal::keep(std::string* why)
{
    if (!m_ground.write(kept(), "1", why))
    {
        return false;
    }

    clear();
    return true;
}

bool Journal::recover(std::string* trouble)
{
    if (m_ground.kind(m_folder) != Ground::Kind::Folder)
    {
        return false;
    }

    if (m_ground.there(kept()))
    {
        clear();
        return false;
    }

    if (count() == 0)
    {
        clear();
        return false;
    }

    *trouble = putBack();

    return true;
}

} // namespace updraft::legacy
