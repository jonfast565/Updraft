#include "Words.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::settings
{

std::vector<std::string> Words::days(const base::Json& days)
{
    std::vector<std::string> out;

    for (const base::Json& d : days.array())
    {
        out.push_back(base::Text::lower(d.asString().substr(0, 3)));
    }

    return out;
}

std::string Words::dayNames(const base::Json& list)
{
    static const std::vector<std::string> known{ "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
    std::vector<std::string> out;

    for (const std::string& d : days(list))
    {
        if (std::find(known.begin(), known.end(), d) != known.end())
        {
            out.push_back(upper(d));
        }
    }

    return out.empty() ? "Every day" : base::Text::join(out, ", ");
}

std::string Words::schedule(const base::Json& s)
{
    std::vector<std::string> out;

    if (s.contains("install_at"))
    {
        out.push_back("not before " + base::Text::replaceAll(s["install_at"].asString(), "T", " "));
    }

    if (s.contains("at"))
    {
        out.push_back(dayNames(s["days"]) + " at " + s["at"].asString() + ", for " +
                      std::to_string(s["duration_minutes"].asInt(120)) + " min");
    }

    return upper(base::Text::join(out, "; "));
}

} // namespace updraft::settings
