// +--------------------------------------------------------------------------------------------------+
// | File:        Make.h                                                                              |
// | Description: The fields shapes are made of.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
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
        Part part = text(key, label, {}, hint);
        part.kind = Part::Number;
        part.least = least;
        part.most = most;

        return part;
    }

    static Part choice(const std::string& key, const char* label, std::vector<std::string> words,
                       std::vector<base::Json> values, const char* hint = "")
    {
        Part part = text(key, label, {}, hint);
        part.kind = Part::Choice;
        part.choices = std::move(words);
        part.values = std::move(values);

        return part;
    }

    static Part lines(const std::string& key, const char* label, Check check, const char* hint, bool needed = false)
    {
        Part part = text(key, label, std::move(check), hint, needed);
        part.kind = Part::Lines;

        return part;
    }

    static Part days(const std::string& key)
    {
        Part part = text(key, "Days", {}, "None ticked: every day.");
        part.kind = Part::Days;

        return part;
    }

    static Part secret(const std::string& key, const char* label, Check check, const char* hint = "",
                       bool needed = false)
    {
        Part part = text(key, label, std::move(check), hint, needed);
        part.kind = Part::Secret;

        return part;
    }

    // "at", "days", ... of a schedule that is the setting itself, or a part of a product.
    static std::vector<Part> schedule(const std::string& under);
};

} // namespace updraft::settings
