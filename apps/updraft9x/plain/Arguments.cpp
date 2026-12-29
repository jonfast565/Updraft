#include "Arguments.h"

#include "Calls.h"

#include "updraft/base/Text.h"

namespace updraft::plain_setup
{

using base::Text;

Arguments Arguments::read(std::string line)
{
    Arguments out;

    for (line = Text::trimmed(line); !line.empty(); line = Text::trimmed(line))
    {
        const std::string low = Text::lower(line);

        if (low.starts_with("/d=") || low.starts_with("/from="))
        {
            const bool isFolder = low.starts_with("/d=");
            std::string path = Text::replaceAll(line.substr(line.find('=') + 1), "\"", "");

            while (path.size() > 3 && path.back() == '\\')
            {
                path.pop_back();
            }

            (isFolder ? out.folder : out.from) = path;
            return out;
        }

        if (!low.starts_with("/s") || (low.size() > 2 && low[2] != ' '))
        {
            out.wrong = true;
            out.silent = out.silent || Text::contains(low, " /s"); // nobody may be there to close a window
            return out;
        }

        out.silent = true;
        line.erase(0, 2);
    }

    return out;
}

Arguments Arguments::ofProgram()
{
    std::string line = Calls::isNt() ? Calls::utf8(GetCommandLineW()) : Calls::fromAnsi(GetCommandLineA());
    const bool isQuoted = line.starts_with('"');
    const std::size_t end = line.find(isQuoted ? '"' : ' ', 1);

    return read(end == std::string::npos ? std::string() : line.substr(end + 1));
}

} // namespace updraft::plain_setup
