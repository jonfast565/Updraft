#include "Common.h"

#include "Cli.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Target.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iosfwd>
#include <iostream>
#include <map>

using namespace updraft;

std::map<std::string, std::string> Common::defines(const std::vector<std::string>& list, bool* ok)
{
    std::map<std::string, std::string> m;

    *ok = true;
    for (const std::string& d : list)
    {
        const std::size_t eq = d.find('=');

        if (d.empty() || eq == 0)
        {
            std::cerr << "error: bad -D '" << d << "' (use NAME=VALUE)\n";

            *ok = false;

            continue;
        }

        m[d.substr(0, eq)] = eq == std::string::npos ? std::string("1") : d.substr(eq + 1);
    }

    return m;
}

bool Common::compileOptions(const Cli& c, uds::CompileOptions* o)
{
    const std::string id = c.isSet("platform") ? c.value("platform") : base::Platform::currentPlatformId();
    const auto target = uds::Target::parse(id);

    if (!target)
    {
        std::cerr << "error: unknown platform '" << c.value("platform") << "' (expected os-arch, e.g. linux-x64)\n";
        return false;
    }

    o->target = *target;
    o->payloadDir = c.value("payload");

    bool ok = true;

    o->defines = defines(c.values("define"), &ok);
    return ok;
}

bool Common::write(const std::string& path, std::string_view data)
{
    std::ofstream out(base::Fs::path(path), std::ios::binary | std::ios::trunc);
    if (out.write(data.data(), std::streamsize(data.size())) && out.flush())
    {
        return true;
    }

    std::cerr << "error: cannot write " << path << "\n";
    return false;
}
