// +--------------------------------------------------------------------------------------------------+
// | File:        Printer.h                                                                           |
// | Description: The class Printer                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/fleet/Condition.h"
#include "updraft/fleet/FieldDef.h"
#include "updraft/fleet/FieldType.h"
#include "updraft/fleet/Unit.h"

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet
{

class Printer
{
public:
    static std::string quoted(std::string_view s)
    {
        return "\"" + base::Text::replaceAll(base::Text::replaceAll(s, "\\", "\\\\"), "\"", "\\\"") + "\"";
    }

    static std::string plain(double d)
    {
        char buf[32];

        std::snprintf(buf, sizeof buf, "%.12g", d);
        return buf;
    }

    // 86400 s -> "1 d", 0.5 GB -> "512 MB": the largest unit that gives a short exact number.
    static std::string quantity(double base, const FieldDef& f);

    static std::optional<std::string> value(FieldType t, const FieldDef& field, const base::Json& v);

    static std::optional<std::string> condition(const Condition& c);

    // Precedence: 0 = or, 1 = and, 2 = not/leaf. A child that binds looser than its parent needs parentheses.
    static std::optional<std::string> node(const base::Json& n, int parentPrec);

private:
    // In the largest unit that gives a short number; `amount` is in the smallest one.
    static std::optional<std::string> shortIn(const std::vector<Unit>& units, double amount, bool wholeOnly);
};

} // namespace updraft::fleet
