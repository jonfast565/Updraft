#include "SystemRandom.h"

#include "NtSystem.h"
#include "SystemDll.h"

#include <cpuid.h>
#include <windows.h>
#include <wincrypt.h>

namespace updraft::win9x
{

namespace
{

class CryptoApi
{
public:
    // Loaded by name: the first Windows 95 does not have it.
    static bool fill(void* to, DWORD size)
    {
        decltype(::CryptAcquireContextA)* acquire = nullptr;
        decltype(::CryptGenRandom)* random = nullptr;
        decltype(::CryptReleaseContext)* release = nullptr;

        if (!SystemDll::find(acquire, "advapi32.dll", "CryptAcquireContextA") ||
            !SystemDll::find(random, "advapi32.dll", "CryptGenRandom") ||
            !SystemDll::find(release, "advapi32.dll", "CryptReleaseContext"))
        {
            return false;
        }

        HCRYPTPROV p = 0;

        if (!acquire(&p, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
        {
            return false;
        }

        const bool ok = random(p, size, static_cast<BYTE*>(to)) != 0;
        release(p, 0);
        return ok;
    }
};

} // namespace

void SystemRandom::gather(legacy::RandomPool& random)
{
    unsigned char own[32] = {};
    if (CryptoApi::fill(own, sizeof own))
    {
        NtSystem::version() > 0 ? random.trust(own, sizeof own) : random.add(own, sizeof own);
    }

    POINT mouse = {};
    MEMORYSTATUS memory = {};
    SYSTEMTIME now = {};
    LARGE_INTEGER fine = {};
    FILETIME made = {}, ended = {}, kernel = {}, user = {};
    DWORD sectors = 0, bytes = 0, free = 0, all = 0;
    memory.dwLength = sizeof memory;
    GetCursorPos(&mouse);
    GlobalMemoryStatus(&memory);
    GetSystemTime(&now);
    QueryPerformanceCounter(&fine);
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user); // not on 95: zeros
    GetDiskFreeSpaceA(nullptr, &sectors, &bytes, &free, &all);
    random.number(mouse);
    random.number(memory);
    random.number(now);
    random.number(fine.QuadPart);
    random.number(made);
    random.number(free);
    random.number(GetTickCount());
    random.number(GetMessagePos());
    random.number(GetCurrentProcessId());
    random.number(GetCurrentThreadId());
    random.number(&random);
}

std::uint64_t SystemRandom::clock()
{
    static const bool cycles = []
    {
        unsigned a = 0, b = 0, c = 0, d = 0;
        return __get_cpuid(1, &a, &b, &c, &d) && (d & 0x10); // the counter; not on a 486
    }();
    if (cycles)
    {
        return __builtin_ia32_rdtsc();
    }

    LARGE_INTEGER t = {};
    QueryPerformanceCounter(&t);
    return std::uint64_t(t.QuadPart);
}

} // namespace updraft::win9x
