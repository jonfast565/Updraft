#include "MacroPush.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <optional>
#include <ostream>
#include <string>

bool MacroPush::read()
{
    return readFile(m_p.value("macro"), &m_macro);
}

updraft::fleet::BuiltCommand MacroPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildMacro(m_macro, frame.target, frame.now, frame.last, frame.minutes);
}

int MacroPush::minutes() const
{
    return updraft::fleet::CommandBuilder::kMacroMinutes;
}

void MacroPush::sayNext(const std::string& /*id*/, const Frame& frame, std::ostream& say) const
{
    say << "it runs only on machines that report within " << frame.minutes << " minute(s); --valid-for changes that\n";
}

bool MacroPush::readFile(const std::string& file, updraft::fleet::Macro* m)
{
    std::string why;

    if (file.empty())
    {
        return wrong("macro needs --macro FILE");
    }

    const auto text = updraft::base::Fs::readFile(file, 1 << 20, &why);
    const auto parsed = text ? updraft::fleet::Macro::parse(*text, &why) : std::nullopt;

    if (!parsed)
    {
        return wrong(file + ": " + why);
    }

    *m = *parsed;

    return true;
}
