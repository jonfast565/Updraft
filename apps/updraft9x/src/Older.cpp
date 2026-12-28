// What the compiler's C library calls and NT 3.1 does not have, made from what it has. Found before the system's own
// when the program is linked, under both names a caller can use: the function, and the pointer to an imported one.
#include <windows.h>

#pragma GCC diagnostic ignored "-Wattributes" // "redeclared without dllimport" is the point

extern "C"
{
    void WINAPI GetSystemTimeAsFileTime(FILETIME* now)
    {
        SYSTEMTIME t;

        GetSystemTime(&t);
        SystemTimeToFileTime(&t, now);
    }

    BOOL WINAPI IsDBCSLeadByteEx(UINT, BYTE c)
    {
        return IsDBCSLeadByte(c);
    }

    // CRTDLL.DLL has none. std::random_device would ask it; this program has its own (SystemRandom), so the answer is
    // no.
    static int noRandom(unsigned*)
    {
        return 22;
    }

    extern void* const updraftSystemTime __asm__("__imp__GetSystemTimeAsFileTime@4");
    extern void* const updraftLeadByte __asm__("__imp__IsDBCSLeadByteEx@8");
    extern void* const updraftRandom __asm__("__imp__rand_s");
    void* const updraftRandom = reinterpret_cast<void*>(&noRandom);
    void* const updraftSystemTime = reinterpret_cast<void*>(&GetSystemTimeAsFileTime);
    void* const updraftLeadByte = reinterpret_cast<void*>(&IsDBCSLeadByteEx);
}
