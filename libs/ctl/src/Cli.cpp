#include "Cli.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>

using namespace updraft;

int Cli::parse(const std::vector<std::string>& args, std::size_t minPos, std::size_t maxPos)
{
    m_p.positionals(0, 1024, "ARG...");

    std::string why;
    if (!m_p.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    if (m_p.helpRequested())
    {
        std::cout << m_p.helpText();
        return kOk;
    }

    const std::size_t n = m_p.positional().size();
    if (n >= minPos && n <= maxPos)
    {
        return kContinue;
    }

    std::cerr << "error: expected "
              << (minPos == maxPos ? std::to_string(minPos) : std::to_string(minPos) + ".." + std::to_string(maxPos))
              << " argument(s)\n";
    return kUsage;
}
