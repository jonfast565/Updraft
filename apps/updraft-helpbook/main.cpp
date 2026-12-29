#include "HelpBookWriter.h"

#include <cstdio>
#include <exception>
#include <map>
#include <string>

// updraft-helpbook apple|chm|winhelp <help folder> <folder for the pages>
int main(int argc, char** argv)
{
    using Write = bool (HelpBookWriter::*)(std::string*) const;

    static const std::map<std::string, Write> kKinds =
    {
        {
            "apple",
            &HelpBookWriter::apple
        },
        {
            "chm",
            &HelpBookWriter::chm
        },
        {
            "winhelp",
            &HelpBookWriter::winHelp
        }
    };

    const auto kind = kKinds.find(argc == 4 ? argv[1] : "");

    if (kind == kKinds.end())
    {
        std::fputs("updraft-helpbook apple|chm|winhelp <help folder> <folder for the pages>\n", stderr);
        return 2;
    }

    try
    {
        const HelpBookWriter writer(argv[2], argv[3]);
        std::string why;

        if ((writer.*kind->second)(&why))
        {
            return 0;
        }

        std::fprintf(stderr, "updraft-helpbook: %s\n", why.c_str());
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "updraft-helpbook: %s\n", e.what());
    }

    return 1;
}
