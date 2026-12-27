#include "MacScript.h"

#include "MacSystem.h"
#include "Mixed.h"
#include "SharedLibrary.h"
#include "updraft/base/Text.h"

#include <algorithm>

#include <AppleEvents.h>
#include <Events.h>

// Not in Retro68's own headers; from Inside Macintosh: Interapplication Communication.
#ifdef __m68k__ // the Component Manager's calls, with the size of the parameters and the number of the function
extern "C"
{
    pascal ComponentInstance OpenDefaultComponent(OSType type, OSType subType) M68K_INLINE(0x7021, 0xA82A);
    pascal OSErr CloseComponent(ComponentInstance instance) M68K_INLINE(0x7008, 0xA82A);
    pascal long OSACompile(ComponentInstance, const AEDesc*, long, unsigned long*)
        M68K_INLINE(0x2F3C, 0x000C, 0x0103, 0x7000, 0xA82A);
    pascal long OSAExecute(ComponentInstance, unsigned long, unsigned long, long, unsigned long*)
        M68K_INLINE(0x2F3C, 0x0010, 0x0003, 0x7000, 0xA82A);
    pascal long OSAScriptError(ComponentInstance, OSType, DescType, AEDesc*)
        M68K_INLINE(0x2F3C, 0x000C, 0x0005, 0x7000, 0xA82A);
    pascal long OSASetActiveProc(ComponentInstance, UniversalProcPtr, long)
        M68K_INLINE(0x2F3C, 0x0008, 0x0009, 0x7000, 0xA82A);
    pascal long OSAGetActiveProc(ComponentInstance, UniversalProcPtr*, long*)
        M68K_INLINE(0x2F3C, 0x0008, 0x000A, 0x7000, 0xA82A);
}
#else
extern "C"
{
    pascal ComponentInstance OpenDefaultComponent(OSType type, OSType subType);
    pascal OSErr CloseComponent(ComponentInstance instance);
}
#endif

namespace updraft::macos9
{

namespace
{

using ScriptId = unsigned long;
constexpr long kScriptError = -1753; // errOSAScriptError: the script's own error, asked for with ScriptError

// AppleScript, looked up when a script runs: without the extension Updraft still opens, and says what is missing.
class AppleScript
{
public:
    AppleScript()
    {
#ifdef __m68k__
        const bool found = !MacSystem::before7() && MacSystem::has('ascr');
#else
        const SharedLibrary library("AppleScriptLib");
        const bool found = library.find("OSACompile", compile) && library.find("OSAExecute", execute) &&
                           library.find("OSAScriptError", scriptError) && library.find("OSASetActiveProc", setActive) &&
                           library.find("OSAGetActiveProc", getActive);
#endif

        if (found)
        {
            m_instance = OpenDefaultComponent('osa ', 'ascr');
        }
    }

    ~AppleScript()
    {
        if (m_instance)
        {
            CloseComponent(m_instance);
        }
    } // takes its scripts with it

    AppleScript(const AppleScript&) = delete;
    AppleScript& operator=(const AppleScript&) = delete;

    explicit operator bool() const { return m_instance != nullptr; }

    ComponentInstance instance() const { return m_instance; }

#ifdef __m68k__
    static long compile(ComponentInstance i, const AEDesc* source, long mode, ScriptId* script)
    {
        return OSACompile(i, source, mode, script);
    }

    static long execute(ComponentInstance i, ScriptId script, ScriptId context, long mode, ScriptId* value)
    {
        return OSAExecute(i, script, context, mode, value);
    }

    static long scriptError(ComponentInstance i, OSType what, DescType type, AEDesc* out)
    {
        return OSAScriptError(i, what, type, out);
    }

    static long setActive(ComponentInstance i, UniversalProcPtr active, long refCon)
    {
        return OSASetActiveProc(i, active, refCon);
    }

    static long getActive(ComponentInstance i, UniversalProcPtr* active, long* refCon)
    {
        return OSAGetActiveProc(i, active, refCon);
    }
#else
    pascal long (*compile)(ComponentInstance, const AEDesc* source, long mode, ScriptId* script) = nullptr;
    pascal long (*execute)(ComponentInstance, ScriptId script, ScriptId context, long mode, ScriptId* value) = nullptr;
    pascal long (*scriptError)(ComponentInstance, OSType what, DescType type, AEDesc* out) = nullptr;
    pascal long (*setActive)(ComponentInstance, UniversalProcPtr active, long refCon) = nullptr;
    pascal long (*getActive)(ComponentInstance, UniversalProcPtr* active, long* refCon) = nullptr;
#endif

private:
    ComponentInstance m_instance = nullptr;
};

// AppleScript calls this now and then while a script runs. Its own version gives other programs time and lets a person stop
// the script with Command-period; this one adds the publisher's time limit.
class Limit
{
public:
    Limit(AppleScript& as, int seconds, const std::function<void()>& idle)
        : m_end(TickCount() + static_cast<unsigned long>(seconds) * 60),
          m_idle(idle)
    {
        as.getActive(as.instance(), &m_usual, &m_usualRefCon);
        as.setActive(as.instance(), Mixed::routine(&Limit::active, kInfo), reinterpret_cast<long>(this));
    }

    bool passed() const { return m_passed; }

private:
    static constexpr unsigned long kInfo = 0xe0; // Pascal: a 2-byte result, one 4-byte parameter

    static pascal OSErr active(long refCon)
    {
        Limit& self = *reinterpret_cast<Limit*>(refCon);

        if (static_cast<long>(TickCount() - self.m_end) >= 0)
        {
            self.m_passed = true;
            return userCanceledErr;
        }

        self.m_idle();

        if (!self.m_usual)
        {
            return noErr;
        }

#ifdef __m68k__
        return reinterpret_cast<pascal OSErr (*)(long)>(self.m_usual)(self.m_usualRefCon);
#else
        return static_cast<OSErr>(CallUniversalProc(self.m_usual, kInfo, self.m_usualRefCon));
#endif
    }

    unsigned long m_end;
    const std::function<void()>& m_idle;
    bool m_passed = false;
    UniversalProcPtr m_usual = nullptr;
    long m_usualRefCon = 0;
};

class ScriptError
{
public:
    static long number(AppleScript& as, long result)
    {
        short code = 0;
        return result == kScriptError && read(as, 'errn', 'shor', &code, sizeof code) == sizeof code ? code : result;
    }

    static std::string message(AppleScript& as)
    {
        char text[200];
        return std::string(text, read(as, 'errs', typeChar, text, sizeof text));
    }

private:
    static std::size_t read(AppleScript& as, OSType what, DescType type, void* to, std::size_t max)
    {
        AEDesc d = { typeNull, nullptr };

        if (as.scriptError(as.instance(), what, type, &d) != noErr || !d.dataHandle)
        {
            return 0;
        }

        const std::size_t n = std::min<std::size_t>(std::size_t(GetHandleSize(d.dataHandle)), max);
        BlockMoveData(*d.dataHandle, to, long(n));
        AEDisposeDesc(&d);
        return n;
    }
};

} // namespace

legacy::RunResult MacScript::run(const std::string& text, int timeoutSeconds, const std::function<void()>& idle)
{
    legacy::RunResult result;
    AppleScript as;

    if (!as)
    {
        result.error = "AppleScript is not installed on this Mac";
        return result;
    }

    // AppleScript's lines end with a return
    const std::string source = base::Text::replaceAll(base::Text::replaceAll(text, "\r\n", "\r"), "\n", "\r");
    AEDesc d;

    if (AECreateDesc(typeChar, source.data(), long(source.size()), &d) != noErr)
    {
        result.error = "Not enough memory";
        return result;
    }

    ScriptId script = 0, value = 0;
    const long compiled = as.compile(as.instance(), &d, 0, &script);
    AEDisposeDesc(&d);

    if (compiled != noErr)
    {
        result.error = "Not a script this Mac understands: " + ScriptError::message(as);
        return result;
    }

    Limit limit(as, timeoutSeconds, idle);
    const long ended = as.execute(as.instance(), script, 0, 0, &value);
    result.end = limit.passed() ? legacy::RunResult::End::TimedOut : legacy::RunResult::End::Exited;
    result.exitCode = int(ScriptError::number(as, ended));

    if (ended != noErr && !limit.passed())
    {
        result.error = ScriptError::message(as); // all there is to say: nothing is printed here
    }

    return result;
}

} // namespace updraft::macos9
