#include "LaunchServices.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

namespace updraft::uds
{

using base::Json;
using base::Text;

std::string LaunchServices::standIn(const std::string& root)
{
    return root + "/launchservices.json";
}

// The stand-in file; an empty object when there is none. False (it is left as it is) when it does not parse.
bool LaunchServices::load(const std::string& root, Json* out, std::string* err)
{
    *out = Json::Object{};

    if (!base::Fs::existsAny(standIn(root)))
    {
        return true;
    }

    std::string why;

    const auto text = base::Fs::readFile(standIn(root), 16u << 20, &why);
    const auto parsed = text ? Json::parse(*text, &why) : std::nullopt;
    if (parsed && parsed->isObject())
    {
        *out = *parsed;

        return true;
    }

    if (err)
    {
        *err = standIn(root) + " is not a LaunchServices stand-in (" + (why.empty() ? "not an object" : why) +
               "); it is left as it is";
    }

    return false;
}

bool LaunchServices::save(const std::string& root, const Json& o, std::string* err)
{
    return base::Fs::makeDirs(root, err) && base::Fs::writeFileAtomic(standIn(root), o.dump(4) + "\n", err);
}

bool LaunchServices::registerApp(const std::string& root, const std::string& appPath, std::string* err)
{
    if (root.empty())
    {
        return nativeRegister(appPath, err);
    }

    Json json;

    if (!load(root, &json, err))
    {
        return false;
    }

    Json reg = json["registered"].isArray() ? json["registered"] : Json(Json::Array{});
    bool known = false;

    for (const Json& p : reg.array())
    {
        known = known || p.asString() == appPath;
    }

    if (!known)
    {
        reg.push(appPath);
    }

    json.set("registered", std::move(reg));
    return save(root, json, err);
}

std::string LaunchServices::defaultHandler(const std::string& root, const std::string& ext)
{
    if (root.empty())
    {
        return nativeDefault(ext);
    }

    Json json;

    if (!load(root, &json, nullptr))
    {
        return {};
    }

    return json["defaults"][Text::lowerUnicode(ext)].asString();
}

bool LaunchServices::setDefaultHandler(const std::string& root, const std::string& ext, const std::string& bundleId,
                                       std::string* err, bool* pending)
{
    if (pending)
    {
        *pending = false;
    }

    if (root.empty())
    {
        return nativeSetDefault(ext, bundleId, err, pending);
    }

    Json json;

    if (!load(root, &json, err))
    {
        return false;
    }

    Json::Object entries = json["defaults"].object(); // empty when absent

    if (bundleId.empty())
    {
        entries.erase(Text::lowerUnicode(ext));
    }
    else
    {
        entries[Text::lowerUnicode(ext)] = bundleId;
    }

    json.set("defaults", Json(std::move(entries)));
    return save(root, json, err);
}

Json LaunchServices::undoDefault(const std::string& root, const std::string& ext, const std::string& previous)
{
    return Json().set("k", "ls_default").set("root", root).set("ext", ext).set("bundle", previous);
}

std::string LaunchServices::applyUndo(const Json& a)
{
    const std::string& root = a["root"].asString();
    const std::string& ext = a["ext"].asString();
    const std::string& prev = a["bundle"].asString();

    if (root.empty() && prev.empty())
    {
        return {}; // the real system cannot "unset" a default; the app's removal does
    }

    std::string err;

    return setDefaultHandler(root, ext, prev, &err) ? std::string() : err;
}

#ifndef __APPLE__
bool LaunchServices::nativeRegister(const std::string&, std::string* err)
{
    if (err)
    {
        *err = "LaunchServices is only available on macOS";
    }

    return false;
}

std::string LaunchServices::nativeDefault(const std::string&)
{
    return {};
}

bool LaunchServices::nativeSetDefault(const std::string&, const std::string&, std::string* err, bool*)
{
    if (err)
    {
        *err = "LaunchServices is only available on macOS";
    }

    return false;
}

#endif

} // namespace updraft::uds
