#include "Make.h"

namespace updraft::settings
{

Make::Part Make::text(const std::string& key, const char* label, Check check, const char* hint, bool needed)
{
    Part part;
    part.key = key;
    part.label = label;
    part.hint = hint;
    part.check = std::move(check);
    part.needed = needed;

    return part;
}

std::vector<Make::Part> Make::schedule(const std::string& under)
{
    return
    {
        text(under + "at", "Starts at", &Rules::time, "Such as 02:30, the machine's own time."), days(under + "days"),
        number(under + "duration_minutes", "For (min)", 1, 1439, "120 when empty."),
        text(under + "install_at", "Not before", &Rules::moment, "Such as 2026-12-20T02:00.")
    };
}

} // namespace updraft::settings
