#include "Shortcut.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/SystemProbe.h"
#include "updraft/uds/SystemRules.h"

namespace updraft::uds
{

Shortcut Shortcut::of(const OpEnv& env, const OpArgs& a)
{
    Shortcut shortcut
    {
        env.path(a.a[0]),
        env.path(a.a[1]),
        a.arg(2),
        a.flagValue("icon"),
        a.flagValue("desc"),
        a.flagValue("workdir"),
        {}
    };

    shortcut.argv.push_back(shortcut.target);

    if (!base::Text::trimmedUnicode(shortcut.args).empty())
    {
        for (const std::string& w : base::Process::splitCommand(shortcut.args))
        {
            shortcut.argv.push_back(w);
        }
    }

    return shortcut;
}

bool Shortcut::hasControlChars() const
{
    for (const std::string* v : { &path, &target, &args, &icon, &desc, &workDir })
    {
        if (SystemRules::hasControlChars(*v))
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::uds
