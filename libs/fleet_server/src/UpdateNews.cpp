#include "UpdateNews.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <algorithm>
#include <utility>

using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Json;

namespace
{

constexpr std::int64_t kMostBytes = 8 * 1024 * 1024;

} // namespace

std::string UpdateNews::digest(const Json& j)
{
    return Crypto::sha256Hex(j.dump());
}

void UpdateNews::Edition::addParts(const Json& byName)
{
    for (const auto& [name, one] : byName.object())
    {
        parts[name] = digest(one);
    }
}

// An end that only moved is no reason to hurry.
UpdateNews::Edition UpdateNews::Edition::policy(const Json& file)
{
    Edition edition;
    edition.serial = file["serial"].integer().value_or(-1);
    Json rest = Json::Object{};

    for (const auto& [key, value] : file.object())
    {
        if (key == "products" || key == "packages")
        {
            edition.addParts(value);
        }
        else if (key != "serial" && key != "expires" && key != "issued")
        {
            rest.set(key, value);
        }
    }

    edition.rest = digest(rest);
    return edition;
}

UpdateNews::Edition UpdateNews::Edition::catalog(const Json& file)
{
    Edition edition;
    edition.serial = file["serial"].integer().value_or(-1);

    for (const Json& one : file["packages"].array())
    {
        edition.parts[one["id"].asString()] = digest(one);
    }

    return edition;
}

bool UpdateNews::Edition::concerns(const Edition& before, const std::vector<std::string>& products) const
{
    if (products.empty() || rest != before.rest)
    {
        return true;
    }

    const auto part = [](const Edition& e, const std::string& name)
    {
        const auto it = e.parts.find(name);

        return it == e.parts.end() ? std::string() : it->second;
    };

    const auto matches = [&](const std::string& p)
    {
        return part(*this, p) != part(before, p);
    };

    return std::ranges::any_of(products, matches);
}

bool UpdateNews::File::take(const std::string& bytes, Edition (*read)(const Json&))
{
    const std::string now = Crypto::sha256Hex(bytes);

    if (now == text)
    {
        return false;
    }

    text = now;

    Edition edition = read(Json::parse(bytes).value_or(Json()));

    if (edition.serial < 0)
    {
        return false; // gone, or half written: what was there is still the newest that is known
    }

    const auto hasSerial = [&](const Edition& old)
    {
        return old.serial == edition.serial;
    };

    std::erase_if(editions, hasSerial);
    editions.push_back(std::move(edition));

    if (editions.size() > kEditions)
    {
        editions.pop_front();
    }

    return true;
}

// An older one than the machine has would be refused there.
bool UpdateNews::File::waits(const Json& seen, const std::vector<std::string>& products) const
{
    const std::int64_t has = seen.integer().value_or(-1);

    if (editions.empty() || has >= editions.back().serial)
    {
        return false;
    }

    const auto before = std::ranges::find(editions, has, &Edition::serial);

    return before == editions.end() || editions.back().concerns(*before, products);
}

bool UpdateNews::look()
{
    if (!m_updates.on())
    {
        return false;
    }

    const auto bytes = [this](std::string_view name)
    {
        const auto file = m_updates.find(std::string(UpdateFolder::kPlace) + std::string(name));

        return file ? Fs::readFile(*file, kMostBytes).value_or(std::string()) : std::string();
    };

    const bool policy = m_policy.take(bytes("channels.json"), &Edition::policy);
    const bool catalog = m_catalog.take(bytes("catalog.json"), &Edition::catalog);
    const std::string trust = m_updates.trustMark();
    const bool trusted = !trust.empty() && std::exchange(m_trust, trust) != trust;

    return policy || catalog || trusted;
}

std::string UpdateNews::waitsFor(const std::string& machine, const Json& seen) const
{
    const auto newer = [&seen](const File& f, const char* what)
    {
        return !f.editions.empty() && seen[what].integer().value_or(-1) < f.editions.back().serial;
    };

    if (!newer(m_policy, "policy") && !newer(m_catalog, "catalog"))
    {
        return {}; // nearly always, and it asks no database
    }

    const std::vector<std::string> products = m_machines.products(machine);
    if (!m_policy.waits(seen["policy"], products) && !m_catalog.waits(seen["catalog"], products))
    {
        return {};
    }

    return "p" + m_policy.mark() + "c" + m_catalog.mark();
}
