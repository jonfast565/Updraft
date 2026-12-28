// +--------------------------------------------------------------------------------------------------+
// | File:        SystemForms.h                                                                       |
// | Description: The class SystemForms                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Make.h"
#include "updraft/model/SystemItems.h"
#include "updraft/settings/SettingPart.h"
#include "updraft/settings/SettingShape.h"

namespace updraft::settings
{

class SystemForms
{
    using Part = SettingPart;

public:
    static SettingShape services();

    static SettingShape files();

    static SettingShape registry();

    static SettingShape preferences();

private:
    static bool left(const base::Json& o) { return o["leave"].asBool(); }

    static std::string path(const std::string& t)
    {
        return SystemItems::pathProblem("linux", t).empty() || SystemItems::pathProblem("windows", t).empty()
                   ? ""
                   : "The whole path of a file there.";
    }

    static bool yesNo(const base::Json& o) { return o["type"].asString() == "yesno"; }

    static Part value()
    {
        Part part = Make::text("value", "Value");
        part.kind = Part::Block;

        return part;
    }

    static Part typed();

    static Part answer();

    // A value of another type means nothing, so it goes.
    static Part kinds();

    static Part system(const std::vector<std::string>& which);

    // Entries of several layers come together by their names; one that says "leave" takes the entry of an earlier layer
    // away.
    static SettingShape list(const char* entry, const char* setting, std::vector<Part> parts, base::Json fresh,
                             std::function<std::string(const base::Json&)> words);
};

} // namespace updraft::settings
