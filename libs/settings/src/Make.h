// +--------------------------------------------------------------------------------------------------+
// | File:        Make.h                                                                              |
// | Description: The fields shapes are made of.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings/SettingPart.h"

namespace updraft::settings
{

// The fields shapes are made of.
class Make
{
    using Part = SettingPart;
    using Rules = SettingCheck;
    using Check = SettingPart::Check;

public:
    static Part text(const std::string& key, const char* label, Check check = {}, const char* hint = "",
                     bool needed = false);

    static Part number(const std::string& key, const char* label, std::int64_t least, std::int64_t most,
                       const char* hint = "")
    {
        Part p = text(key, label, {}, hint);
        p.kind = Part::Number;
        p.least = least;
        p.most = most;
        return p;
    }

    static Part choice(const std::string& key, const char* label, std::vector<std::string> words,
                       std::vector<base::Json> values, const char* hint = "")
    {
        Part p = text(key, label, {}, hint);
        p.kind = Part::Choice;
        p.choices = std::move(words);
        p.values = std::move(values);
        return p;
    }

    static Part lines(const std::string& key, const char* label, Check check, const char* hint, bool needed = false)
    {
        Part p = text(key, label, std::move(check), hint, needed);
        p.kind = Part::Lines;
        return p;
    }

    static Part days(const std::string& key)
    {
        Part p = text(key, "Days", {}, "None ticked: every day.");
        p.kind = Part::Days;
        return p;
    }

    static Part secret(const std::string& key, const char* label, Check check, const char* hint = "",
                       bool needed = false)
    {
        Part p = text(key, label, std::move(check), hint, needed);
        p.kind = Part::Secret;
        return p;
    }

    // "at", "days", ... of a schedule that is the setting itself, or a part of a product.
    static std::vector<Part> schedule(const std::string& under);
};

} // namespace updraft::settings
