// +--------------------------------------------------------------------------------------------------+
// | File:        Doc.h                                                                               |
// | Description: Small reads and edits on the policy document.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Version.h"

namespace updraft::publish
{

// Small reads and edits on the policy document.
class Doc
{
    using Obj = base::Json::Object;

public:
    static std::string badVersion(const std::string& v)
    {
        return base::Version::parse(v) ? std::string() : "'" + v + "' is not a valid semantic version";
    }

    static std::string canon(const std::string& v) { return base::Version::parse(v)->toString(); }

    static bool has(const base::Json& array, const std::string& v);

    // `o[key]` replaced by `value`, or removed when `value` is an empty object.
    static void put(Obj& o, std::string_view key, Obj value);

    static Obj channel(const Obj& product, const std::string& name)
    {
        return base::Json(product)["channels"][name].object();
    }

    static void setChannel(Obj& product, const std::string& name, Obj c)
    {
        Obj channels = base::Json(product)["channels"].object();
        channels[name] = base::Json(std::move(c));

        product["channels"] = base::Json(std::move(channels));
    }

    static bool hasChannel(const Obj& product, const std::string& name)
    {
        return base::Json(product)["channels"].contains(name);
    }
};

} // namespace updraft::publish
