#include "PackagesOption.h"

#include <array>

using updraft::base::CommandLine;
using updraft::fleet::Packages;

namespace {
struct Way { const char *option; Packages::Op op; bool names; const char *help; };
constexpr std::array<Way, 6> kWays = {{
    {"install", Packages::Op::Install, true, "Install a package, NAME or NAME=VERSION (repeatable)"},
    {"remove", Packages::Op::Remove, true, "Remove a package (repeatable)"},
    {"update", Packages::Op::Upgrade, true, "Update a package where it is installed (repeatable)"},
    {"upgrade", Packages::Op::Upgrade, false, "Install every waiting software update"},
    {"system-update", Packages::Op::SystemUpdate, false, "Install the operating system's own updates (never restarts)"},
    {"refresh", Packages::Op::Refresh, false, "Refresh the package lists"},
}};
}

void PackagesOption::add(CommandLine *p, const std::string &before)
{
    for (const Way &w : kWays) p->add({w.option, w.names ? "name" : "", before + w.help, "", {}, w.names});
}

bool PackagesOption::given(const CommandLine &p)
{
    for (const Way &w : kWays) if (p.isSet(w.option)) return true;
    return false;
}

bool PackagesOption::read(const CommandLine &p, Packages *out, std::string *why)
{
    const Way *way = nullptr;
    int given = 0;
    for (const Way &w : kWays) if (p.isSet(w.option)) { way = &w; ++given; }
    if (given != 1) { *why = std::string("give one of ") + kUsage; return false; }
    Packages wanted{way->op, {}};
    if (way->names)
        for (const std::string &a : p.values(way->option)) {
            const std::size_t eq = a.find('=');
            wanted.packages.push_back({a.substr(0, eq), eq == std::string::npos ? std::string() : a.substr(eq + 1)});
        }
    return Packages::read(Packages::toJson(wanted), out, why);
}
