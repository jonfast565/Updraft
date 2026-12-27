#include "Arguments.h"

#include "updraft/base/Text.h"
#include "updraft/model/InstallerSpec.h"

#include <cstdio>

namespace updraft::legacy
{

std::vector<std::string> Arguments::of(const InstallerSpec& spec, const std::string& file)
{
    std::vector<std::string> args = spec.args.empty() ? defaults(spec.type) : spec.args;

    for (std::string& a : args)
    {
        a = base::Text::replaceAll(base::Text::replaceAll(a, "{file}", file), "{root}", spec.root);
    }

    return args;
}

std::vector<std::string> Arguments::defaults(InstallerSpec::Type type)
{
    if (type == InstallerSpec::Type::Nsis)
    {
        return { "/S" };
    }

    if (type == InstallerSpec::Type::Inno)
    {
        return { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-" };
    }

    return {};
}

} // namespace updraft::legacy
