// +--------------------------------------------------------------------------------------------------+
// | File:        AppleScript.h                                                                       |
// | Description: AppleScript, looked up when a script runs: without the extension Updraft still      |
// |              opens, and says what is missing.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <Files.h>
#include <MixedMode.h>
#include <AppleEvents.h>
#include <Events.h>

extern "C"
{
#ifdef __m68k__
    // Not in Retro68's own headers; from Inside Macintosh: Interapplication Communication.
    // the Component Manager's calls, with the size of the parameters and the number of the function
    pascal ComponentInstance OpenDefaultComponent(OSType type, OSType subType) M68K_INLINE(0x7021, 0xA82A);

    pascal OSErr CloseComponent(ComponentInstance instance) M68K_INLINE(0x7008, 0xA82A);
    pascal long OSACompile(ComponentInstance, const AEDesc*, long, unsigned long*)
        M68K_INLINE(0x2F3C, 0x000C, 0x0103, 0x7000, 0xA82A);

    pascal long OSAExecute(ComponentInstance, unsigned long, unsigned long, long, unsigned long*)
        M68K_INLINE(0x2F3C, 0x0010, 0x0003, 0x7000, 0xA82A);

    pascal long OSAScriptError(ComponentInstance, OSType, DescType, AEDesc*)
        M68K_INLINE(0x2F3C, 0x000C, 0x0005, 0x7000, 0xA82A);

    pascal long OSADisplay(ComponentInstance, unsigned long, DescType, long, AEDesc*)
        M68K_INLINE(0x2F3C, 0x0010, 0x0004, 0x7000, 0xA82A);

    pascal long OSASetActiveProc(ComponentInstance, UniversalProcPtr, long)
        M68K_INLINE(0x2F3C, 0x0008, 0x0009, 0x7000, 0xA82A);

    pascal long OSAGetActiveProc(ComponentInstance, UniversalProcPtr*, long*)
        M68K_INLINE(0x2F3C, 0x0008, 0x000A, 0x7000, 0xA82A);

#else
    pascal ComponentInstance OpenDefaultComponent(OSType type, OSType subType);
    pascal OSErr CloseComponent(ComponentInstance instance);
#endif
}

namespace updraft::macos9
{

// AppleScript, looked up when a script runs: without the extension Updraft still opens, and says what is missing.
class AppleScript
{
    using ScriptId = unsigned long;

public:
    AppleScript();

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

    static long display(ComponentInstance i, ScriptId value, DescType type, long mode, AEDesc* out)
    {
        return OSADisplay(i, value, type, mode, out);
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
    pascal long (*display)(ComponentInstance, ScriptId value, DescType type, long mode, AEDesc* out) = nullptr;
    pascal long (*setActive)(ComponentInstance, UniversalProcPtr active, long refCon) = nullptr;
    pascal long (*getActive)(ComponentInstance, UniversalProcPtr* active, long* refCon) = nullptr;
#endif

private:
    ComponentInstance m_instance = nullptr;
};

} // namespace updraft::macos9
