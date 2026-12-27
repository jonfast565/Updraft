#include "LicenseBook.h"

#include "Activation.h"
#include "LicenseKey.h"

#include "updraft/base/Fs.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"

#include <chrono>
#include <climits>

using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;

int LicenseBook::intOr(const Json& v, int def)
{
    const auto n = v.integer();
    return n && *n >= INT_MIN && *n <= INT_MAX ? int(*n) : def;
}

bool LicenseBook::isDate(const std::string& text)
{
    int y = 0;
    int m = 0;
    int d = 0;

    if (text.size() != 10 || text[4] != '-' || text[7] != '-')
    {
        return false;
    }

    if (!Text::fixedDigits(text, 0, 4, &y) || !Text::fixedDigits(text, 5, 2, &m) || !Text::fixedDigits(text, 8, 2, &d))
    {
        return false;
    }

    return std::chrono::year_month_day(std::chrono::year(y), std::chrono::month(unsigned(m)),
                                       std::chrono::day(unsigned(d)))
        .ok();
}

std::string LicenseBook::today()
{
    const auto t = updraft::base::LocalTime::fromUtc(Time::now());
    std::string s(10, '\0');
    std::snprintf(s.data(), s.size() + 1, "%04d-%02d-%02d", t.year, t.month, t.day);
    return s;
}

Json LicenseBook::keyJson(const LicenseKey& k)
{
    Json acts = Json::Array{};

    for (const Activation& a : k.activations)
    {
        acts.push(Json()
                      .set("machine", a.machine)
                      .set("product", a.product)
                      .set("version", a.version)
                      .set("platform", a.platform)
                      .set("when", a.when ? Time::toIso(*a.when) : std::string()));
    }

    return Json()
        .set("key", k.key)
        .set("edition", k.edition)
        .set("product", k.product)
        .set("seats", k.seats)
        .set("expires", k.expires)
        .set("revoked", k.revoked)
        .set("values", k.values)
        .set("activations", acts);
}

LicenseKey LicenseBook::keyFrom(const Json& o)
{
    LicenseKey k;
    k.key = o["key"].asString();
    k.edition = o["edition"].asString();
    k.product = o["product"].asString();
    k.seats = intOr(o["seats"], 1);
    k.expires = isDate(o["expires"].asString()) ? o["expires"].asString() : std::string();
    k.revoked = o["revoked"].asBool();

    if (o["values"].isObject())
    {
        k.values = o["values"];
    }

    for (const Json& a : o["activations"].array())
    {
        k.activations.push_back(
        {
            a["machine"].asString(), a["product"].asString(), a["version"].asString(), a["platform"].asString(),
            Time::parseIso(a["when"].asString())
        });
    }

    return k;
}

bool LicenseBook::load(const std::string& file, std::string* err)
{
    if (file.empty() || !Fs::existsAny(file))
    {
        return true;
    }

    const auto text = Fs::readFile(file, 64u << 20);

    if (!text)
    {
        *err = "cannot read " + file;
        return false;
    }

    const auto root = Json::parse(*text);

    if (!root || !root->isObject())
    {
        *err = file + " is not valid JSON";
        return false;
    }

    for (const Json& v : (*root)["keys"].array())
    {
        LicenseKey k = keyFrom(v);
        if (!k.key.empty())
        {
            keys[k.key] = std::move(k);
        }
    }

    return true;
}

bool LicenseBook::save(const std::string& file) const
{
    if (file.empty())
    {
        return true;
    }

    Json all = Json::Array{};

    for (const auto& [name, k] : keys)
    {
        all.push(keyJson(k));
    }

    return Fs::writeFileAtomic(file, Json().set("keys", all).dump(4) + "\n");
}
