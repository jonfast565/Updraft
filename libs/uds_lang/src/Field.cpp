#include "updraft/uds/FieldIR.h"

#include "updraft/base/Regex.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::uds
{

bool validateField(const FieldIR& f, const std::string& value, std::string* normalized, std::string* why)
{
    using base::Text;

    auto fail = [&](const std::string& m)
    {
        if (why)
        {
            *why = m;
        }

        return false;
    };

    if (f.kind == "check")
    {
        // only ASCII words are accepted, so ASCII lower-casing decides the same as Unicode would
        const std::string lower = Text::lower(Text::trimmedUnicode(value));
        const bool on = lower == "1" || lower == "true" || lower == "yes" || lower == "on";

        const bool off = lower.empty() || lower == "0" || lower == "false" || lower == "no" || lower == "off";
        if (!on && !off)
        {
            return fail("'" + value + "' is not a yes/no value");
        }

        if (f.required && !on)
        {
            return fail("must be ticked");
        }

        if (normalized)
        {
            *normalized = on ? "1" : "0";
        }

        return true;
    }

    // No field takes a line break or other control character (the wizard cannot type one; the command line can), and
    // answers end up in files and command lines.
    for (const char c : value)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
        {
            return fail("contains a control character");
        }
    }

    if (f.required && Text::trimmedUnicode(value).empty())
    {
        return fail("is required");
    }

    const bool listed = std::find(f.options.begin(), f.options.end(), value) != f.options.end();
    if ((f.kind == "combo" || f.kind == "radio") && !(value.empty() && !f.required) && !listed)
    {
        return fail("'" + value + "' is not one of: " + Text::join(f.options, ", "));
    }

    if (!f.pattern.empty() && !value.empty())
    {
        // \A...\z: with a plain ^...$ wrapper (or an author's own $), "80\n" would match "[0-9]+"
        const auto re = base::Regex::compile(f.pattern);
        if (!re || !re->matchesWhole(value))
        {
            return fail("'" + value + "' does not match " + f.pattern);
        }
    }

    if (normalized)
    {
        *normalized = value;
    }

    return true;
}

} // namespace updraft::uds
