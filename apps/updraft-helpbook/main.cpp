#include "HelpBookWriter.h"

#include <cstdio>
#include <exception>
#include <string>

// updraft-helpbook apple|chm <help folder> <folder for the pages>
int main(int argc, char** argv)
{
    const std::string kind = argc == 4 ? argv[1] : "";

    if (kind != "apple" && kind != "chm")
    {
        std::fputs("updraft-helpbook apple|chm <help folder> <folder for the pages>\n", stderr);
        return 2;
    }

    try
    {
        const HelpBookWriter writer(argv[2], argv[3]);
        std::string why;

        if (kind == "apple" ? writer.apple(&why) : writer.chm(&why))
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
