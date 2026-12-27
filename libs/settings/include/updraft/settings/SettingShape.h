// +--------------------------------------------------------------------------------------------------+
// | File:        SettingShape.h                                                                      |
// | Description: How a setting of the type Object is filled in: one set of fields, a list of         |
// |              entries, or entries by name.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/settings/Export.h"
#include "updraft/settings/SettingPart.h"
#include "updraft/settings/SettingsFor.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace updraft::settings
{

// How a setting of the type Object is filled in: one set of fields, a list of entries, or entries by name. The checks
// are the parsers' own where they may be used here; what only the agent reads is checked by the same rules (a test
// compares the two).
struct UPDRAFT_SETTINGS_EXPORT SettingShape
{
    using Json = base::Json;

    enum Layout
    {
        One,
        List,
        Named
    };

    using For = SettingsFor;
    Layout layout = One;
    std::string entry; // what one of them is called
    std::vector<SettingPart> parts;
    int most = 0;                                    // entries
    SettingPart::Check nameProblem;                  // Named
    std::function<std::string(const Json&)> problem; // of the whole setting
    std::function<std::string(const Json&)> words;   // of one entry: "Mon, Tue, 22:00 to 05:00"
    Json fresh = Json::Object{};                     // a new entry

    static const SettingShape* of(const std::string& path, For whom = For::Agents); // null: it has no parts
    static std::vector<std::string> paths();
    std::string summary(const Json& value) const; // of the whole setting, in one line

    static std::string nothing(const base::Json&);
    static SettingShape window();
    static std::string nearbyProblem(const base::Json& o);
    static SettingShape nearby();
    static bool isPackage(const base::Json& p);
    static SettingPart productKind();
    static std::string productProblem(const base::Json& p);
    static std::string productsProblem(const base::Json& all);
    static SettingShape productList(std::vector<SettingPart> parts);
    static SettingShape products();
    static SettingShape oldProducts();
    static SettingShape entries(SettingPart::Check pattern);
    static SettingShape templates();
    static std::string imagesProblem(const base::Json& all);
    static SettingShape images();
    static std::vector<SettingPart> networkParts();
    static SettingShape networks();
    static SettingShape proxy(bool old);
    static SettingShape bootFile();
    static SettingShape addressRange();
    static SettingShape windowsShare();
    static SettingShape admins();
    static const std::map<std::string, SettingShape>& shapes();
};

} // namespace updraft::settings
