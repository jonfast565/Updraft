#include "AppleScript.h"

#include "MacSystem.h"
#include "SharedLibrary.h"

#include <AppleEvents.h>
#include <Events.h>

namespace updraft::macos9
{

AppleScript::AppleScript()
{
#ifdef __m68k__
    const bool found = !MacSystem::before7() && MacSystem::has('ascr');
#else
    const SharedLibrary library("AppleScriptLib");
    const bool found = library.find("OSACompile", compile) && library.find("OSAExecute", execute) &&
                       library.find("OSAScriptError", scriptError) && library.find("OSADisplay", display) &&
                       library.find("OSASetActiveProc", setActive) && library.find("OSAGetActiveProc", getActive);
#endif

    if (found)
    {
        m_instance = OpenDefaultComponent('osa ', 'ascr');
    }
}

} // namespace updraft::macos9
