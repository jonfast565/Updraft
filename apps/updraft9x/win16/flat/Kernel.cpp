// What the programs take from KERNEL32.DLL. Where 3.1 has nothing of the kind, the answer is that of Win32s: no.
#include "Export.h"
#include "Exports.h"
#include "Files.h"
#include "Near.h"
#include "Object.h"

#include <cstring>

extern "C" void leave(int code);
extern "C" void leaveNetwork();
extern "C" char* getenv(const char*);

namespace updraft::win16
{

namespace
{

DWORD s_error = 0;

struct __attribute__((packed)) TaskEntry
{
    std::uint32_t size;
    std::uint16_t task;
    std::uint16_t parent;
    std::uint16_t instance;
    std::uint16_t module;
    std::uint16_t ss;
    std::uint16_t sp;
    std::uint16_t stackTop;
    std::uint16_t stackMinimum;
    std::uint16_t stackBottom;
    std::uint16_t events;
    std::uint16_t queue;
    char name[10];
    std::uint16_t pspOffset;
    std::uint16_t next;
};

std::uint32_t lower(const char* path, unsigned function, unsigned cx = 0)
{
    Registers r = {};
    r.ax = std::uint16_t(function);
    r.cx = std::uint16_t(cx);

    if (Near::dos(r, path))
    {
        return r.cx;
    }

    setError(Files::error(r));
    return ~0u;
}

bool same(const char* a, const char* b)
{
    return lstrcmpiA(a, b) == 0;
}

void copy(char* to, const char* from, std::size_t size)
{
    lstrcpynA(to, from, int(size));
}

const char* moduleOf(const char* dll) // KERNEL32.DLL, or a whole path to it
{
    static char name[16];
    const char* slash = std::strrchr(dll, '\\');

    copy(name, slash ? slash + 1 : dll, sizeof name);

    if (char* dot = std::strchr(name, '.'))
    {
        *dot = 0;
    }

    return name;
}

const Exports* const kLibraries[] = { &kKernel, &kUser, &kGdi, &kCrt, &kVersion, &kDialogs, &kSockets, &kControls };

const Exports* library(const char* dll)
{
    for (const Exports* e : kLibraries)
    {
        if (!same(moduleOf(dll), e->dll))
        {
            continue;
        }

        if (e == &kSockets && !Near::module("WINSOCK"))
        {
            return nullptr; // no network
        }

        return e;
    }

    return nullptr;
}

}

void setError(DWORD error)
{
    s_error = error;
}

const void* exported(const char* dll, const char* name)
{
    const Exports* e = library(dll);
    for (std::size_t i = 0; e && i < e->count; ++i)
    {
        if (!std::strcmp(e->first[i].name, name))
        {
            return e->first[i].at;
        }
    }

    return nullptr;
}

} // namespace updraft::win16

using namespace updraft::win16;
extern "C"
{
    void WINAPI SetLastError(DWORD error)
    {
        setError(error);
    }

    DWORD WINAPI GetLastError()
    {
        return s_error;
    }

    DWORD WINAPI GetVersion()
    {
        return 0x80000000 | (Near::boot().windows & 0xffff);
    }

    UINT WINAPI SetErrorMode(UINT how)
    {
        return K16("SETERRORMODE")(W(how | 0x8000));
    }

    void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) {}

    void WINAPI EnterCriticalSection(LPCRITICAL_SECTION) {}

    void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION) {}

    void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}

    LPVOID WINAPI TlsGetValue(DWORD)
    {
        return nullptr;
    }

    LPTOP_LEVEL_EXCEPTION_FILTER WINAPI SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER)
    {
        return nullptr;
    }

    HANDLE WINAPI GetCurrentProcess()
    {
        return HANDLE(-1);
    }

    DWORD WINAPI GetCurrentProcessId()
    {
        return K16("GETCURRENTTASK")() & 0xffff;
    }

    DWORD WINAPI GetCurrentThreadId()
    {
        return GetCurrentProcessId();
    }

    DWORD WINAPI ResumeThread(HANDLE)
    {
        return DWORD(-1);
    }

    BOOL WINAPI GetProcessTimes(HANDLE, LPFILETIME, LPFILETIME, LPFILETIME, LPFILETIME)
    {
        return FALSE;
    }

    HANDLE WINAPI CreateMutexA(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR)
    {
        setError(ERROR_CALL_NOT_IMPLEMENTED);
        return nullptr;
    }

    HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCSTR)
    {
        return Files::add(Object::Event, 0);
    }

    BOOL WINAPI SetEvent(HANDLE h)
    {
        if (Object* o = Files::of(h, Object::Event))
        {
            o->number = 1;
        }

        return TRUE;
    }

    BOOL WINAPI GetComputerNameA(LPSTR, LPDWORD)
    {
        setError(ERROR_CALL_NOT_IMPLEMENTED);
        return FALSE;
    }

    BOOL WINAPI VirtualLock(LPVOID, SIZE_T)
    {
        return FALSE;
    }

    BOOL WINAPI VirtualUnlock(LPVOID, SIZE_T)
    {
        return FALSE;
    }

    HLOCAL WINAPI LocalFree(HLOCAL)
    {
        return nullptr;
    }

    BOOL WINAPI IsDBCSLeadByte(BYTE c)
    {
        return K16("ISDBCSLEADBYTE")(W(unsigned(c))) & 0xffff;
    }

    DWORD WINAPI GetTickCount()
    {
        return U16("GETTICKCOUNT")();
    }

    BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER* to)
    {
        to->QuadPart = GetTickCount();
        return TRUE;
    }

    void WINAPI GetLocalTime(LPSYSTEMTIME to)
    {
        Registers r = {};

        std::memset(to, 0, sizeof *to);
        r.ax = 0x2a00;
        Near::dos(r);
        to->wYear = r.cx;
        to->wMonth = r.dx >> 8;
        to->wDay = r.dx & 255;
        to->wDayOfWeek = r.ax & 255;
        r = {};
        r.ax = 0x2c00;
        Near::dos(r);
        to->wHour = r.cx >> 8;
        to->wMinute = r.cx & 255;
        to->wSecond = r.dx >> 8;
        to->wMilliseconds = WORD((r.dx & 255) * 10);
    }

    BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME* s, LPFILETIME to)
    {
        const int y = s->wYear - (s->wMonth <= 2);
        const int era = y / 400;
        const int yoe = y - era * 400;
        const int doy = (153 * (s->wMonth + (s->wMonth > 2 ? -3 : 9)) + 2) / 5 + s->wDay - 1;
        const long days = era * 146097L + yoe * 365L + yoe / 4 - yoe / 100 + doy - 584694L; // from 1601
        const unsigned long long all =
            (days * 86400ull + s->wHour * 3600ul + s->wMinute * 60ul + s->wSecond) * 10000000ull +
            s->wMilliseconds * 10000ull;

        to->dwLowDateTime = DWORD(all);
        to->dwHighDateTime = DWORD(all >> 32);
        return TRUE;
    }

    LONG WINAPI CompareFileTime(const FILETIME* a, const FILETIME* b)
    {
        const DWORD x = a->dwHighDateTime == b->dwHighDateTime ? a->dwLowDateTime : a->dwHighDateTime;
        const DWORD y = a->dwHighDateTime == b->dwHighDateTime ? b->dwLowDateTime : b->dwHighDateTime;

        return x < y ? -1 : x > y;
    }

    // 3.1 knows no time zone but the one that DOS programs take from TZ.
    static int s_bias()
    {
        const char* z = getenv("TZ");
        int n = 0;
        bool minus = false;

        while (z && *z && !(*z >= '0' && *z <= '9'))
        {
            minus = *z++ == '-';
        }

        while (z && *z >= '0' && *z <= '9')
        {
            n = n * 10 + *z++ - '0';
        }

        return minus ? -n * 60 : n * 60;
    }

    DWORD WINAPI GetTimeZoneInformation(LPTIME_ZONE_INFORMATION to)
    {
        std::memset(to, 0, sizeof *to);
        to->Bias = s_bias();
        return TIME_ZONE_ID_UNKNOWN;
    }

    void WINAPI GetSystemTime(LPSYSTEMTIME to)
    {
        GetLocalTime(to);

        FILETIME f;
        const int bias = s_bias();

        if (!bias)
        {
            return;
        }

        SystemTimeToFileTime(to, &f);

        unsigned long long all =
            ((unsigned long long)(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 600000000ull + bias; // minutes
        const unsigned minutes = unsigned(all % 1440);
        long z = long(all / 1440) + 584694L; // days, from the first of March of the year 0

        to->wDayOfWeek = WORD((all / 1440 + 1) % 7);

        const int era = int(z / 146097);
        const int doe = int(z - era * 146097L);
        const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        const int mp = (5 * doy + 2) / 153;

        to->wDay = WORD(doy - (153 * mp + 2) / 5 + 1);
        to->wMonth = WORD(mp < 10 ? mp + 3 : mp - 9);
        to->wYear = WORD(yoe + era * 400 + (to->wMonth <= 2));
        to->wHour = WORD(minutes / 60);
        to->wMinute = WORD(minutes % 60);
    }

    // Others work meanwhile: there is one thread for all of Windows.
    void WINAPI Sleep(DWORD time)
    {
        const DWORD began = GetTickCount();
        do
        {
            char message[18];

            U16("PEEKMESSAGE")(P(message), W(0u), W(0u), W(0u), W(0u));
            K16("YIELD")();
        } while (GetTickCount() - began < time);
    }

    int WINAPI lstrcmpiA(LPCSTR a, LPCSTR b)
    {
        const auto up = [](char c)
        {
            return c >= 'a' && c <= 'z' ? c - 32 : int(static_cast<unsigned char>(c));
        };

        while (*a && up(*a) == up(*b))
        {
            ++a, ++b;
        }

        return up(*a) - up(*b);
    }

    LPSTR WINAPI lstrcpynA(LPSTR to, LPCSTR from, int n)
    {
        int i = 0;

        for (; i + 1 < n && from[i]; ++i)
        {
            to[i] = from[i];
        }

        if (n > 0)
        {
            to[i] = 0;
        }

        return to;
    }

    HANDLE WINAPI CreateFileA(LPCSTR path, DWORD access, DWORD, LPSECURITY_ATTRIBUTES, DWORD how, DWORD, HANDLE)
    {
        const int mode = access & GENERIC_WRITE ? access & GENERIC_READ ? 2 : 1 : 0;
        const bool there = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;

        if (how == CREATE_NEW && there)
        {
            setError(ERROR_FILE_EXISTS);
            return INVALID_HANDLE_VALUE;
        }

        if (!there && (how == OPEN_EXISTING || how == TRUNCATE_EXISTING))
        {
            setError(ERROR_FILE_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }

        const bool make = how == CREATE_ALWAYS || how == TRUNCATE_EXISTING || !there;
        const int file = Files::open(path, mode, make);

        if (file < 0)
        {
            return INVALID_HANDLE_VALUE;
        }

        const HANDLE h = Files::add(Object::File, file);

        if (Object* o = Files::of(h, Object::File))
        {
            lstrcpynA(o->path, path, sizeof o->path);
        }

        return h ? h : INVALID_HANDLE_VALUE;
    }

    BOOL WINAPI CloseHandle(HANDLE h)
    {
        if (const Object* o = Files::of(h, Object::File))
        {
            Files::close(o->number);
        }

        Files::remove(h);
        return TRUE;
    }

    BOOL WINAPI ReadFile(HANDLE h, LPVOID to, DWORD count, LPDWORD done, LPOVERLAPPED)
    {
        const Object* o = Files::of(h, Object::File);
        const int n = o ? Files::read(o->number, to, count) : -1;

        *done = DWORD(n > 0 ? n : 0);

        return n >= 0;
    }

    BOOL WINAPI WriteFile(HANDLE h, LPCVOID from, DWORD count, LPDWORD done, LPOVERLAPPED)
    {
        const Object* o = Files::of(h, Object::File);
        const int n = o ? Files::write(o->number, from, count) : -1;

        *done = DWORD(n > 0 ? n : 0);

        if (n >= 0 && DWORD(n) < count)
        {
            setError(ERROR_DISK_FULL); // DOS only writes less
        }

        return n >= 0 && DWORD(n) == count;
    }

    // DOS has no files beyond 2 GB.
    DWORD WINAPI SetFilePointer(HANDLE h, LONG to, PLONG high, DWORD from)
    {
        const Object* o = Files::of(h, Object::File);

        if (!o || (high && *high != 0))
        {
            setError(ERROR_INVALID_PARAMETER);
            return INVALID_SET_FILE_POINTER;
        }

        return DWORD(Files::seek(o->number, to, int(from)));
    }

    BOOL WINAPI FlushFileBuffers(HANDLE h)
    {
        const Object* o = Files::of(h, Object::File);

        return o && Files::commit(o->number);
    }

    BOOL WINAPI SetFileTime(HANDLE h, const FILETIME*, const FILETIME*, const FILETIME* changed)
    {
        const Object* o = Files::of(h, Object::File);
        unsigned date = 0;
        unsigned time = 0;

        return o && changed && Files::split(*changed, &date, &time) && Files::stamp(o->number, date, time);
    }

    DWORD WINAPI GetFileType(HANDLE h)
    {
        return Files::of(h, Object::File) ? FILE_TYPE_DISK : FILE_TYPE_UNKNOWN;
    }

    BOOL WINAPI GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION to)
    {
        const Object* o = Files::of(h, Object::File);
        WIN32_FIND_DATAA data;
        unsigned char dta[44];

        if (!o || !Files::search(o->path, dta, false))
        {
            return FALSE;
        }

        Files::filled(&data, dta);
        std::memset(to, 0, sizeof *to);
        to->dwFileAttributes = data.dwFileAttributes;
        to->ftLastWriteTime = data.ftLastWriteTime;
        to->nFileSizeLow = data.nFileSizeLow;
        to->nNumberOfLinks = 1;
        return TRUE;
    }

    DWORD WINAPI GetFileAttributesA(LPCSTR path)
    {
        char plain[MAX_PATH];

        lstrcpynA(plain, path, sizeof plain);

        const std::size_t n = std::strlen(plain);
        if (n > 3 && plain[n - 1] == '\\')
        {
            plain[n - 1] = 0;
        }

        const DWORD out = lower(plain, 0x4300);

        const char* dot = std::strrchr(plain, '.');
        if (out == ~0u && dot && !lstrcmpiA(dot, ".DLL") && library(plain))
        {
            return FILE_ATTRIBUTE_NORMAL; // this program is that library
        }

        return out == ~0u ? INVALID_FILE_ATTRIBUTES : out & 63 ? out & 63 : FILE_ATTRIBUTE_NORMAL;
    }

    BOOL WINAPI SetFileAttributesA(LPCSTR path, DWORD how)
    {
        return lower(path, 0x4301, how & 39) != ~0u;
    }

    BOOL WINAPI DeleteFileA(LPCSTR path)
    {
        return lower(path, 0x4100) != ~0u;
    }

    BOOL WINAPI CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES)
    {
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        {
            setError(ERROR_ALREADY_EXISTS);
            return FALSE;
        }

        return lower(path, 0x3900) != ~0u;
    }

    BOOL WINAPI RemoveDirectoryA(LPCSTR path)
    {
        return lower(path, 0x3a00) != ~0u;
    }

    BOOL WINAPI MoveFileA(LPCSTR from, LPCSTR to)
    {
        Registers r = {};
        r.ax = 0x5600;

        if (Near::dos(r, from, to))
        {
            return TRUE;
        }

        setError(Files::error(r));
        return FALSE;
    }

    BOOL WINAPI CopyFileA(LPCSTR from, LPCSTR to, BOOL onlyNew)
    {
        static char part[0x4000];

        if (onlyNew && GetFileAttributesA(to) != INVALID_FILE_ATTRIBUTES)
        {
            setError(ERROR_FILE_EXISTS);
            return FALSE;
        }

        const int a = Files::open(from, 0, false);
        const int b = a < 0 ? -1 : Files::open(to, 1, true);
        bool good = b >= 0;

        for (int n; good && (n = Files::read(a, part, sizeof part)) != 0;)
        {
            good = n > 0 && Files::write(b, part, unsigned(n)) == n;
        }

        if (a >= 0)
        {
            Files::close(a);
        }

        if (b >= 0)
        {
            Files::close(b);
        }

        if (b >= 0 && !good)
        {
            DeleteFileA(to);
        }

        return good;
    }

    HANDLE WINAPI FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA to)
    {
        unsigned char dta[44];

        if (!Files::search(pattern, dta, false))
        {
            return INVALID_HANDLE_VALUE;
        }

        const HANDLE h = Files::add(Object::Find, 0);
        Object* o = Files::of(h, Object::Find);

        if (!o)
        {
            return INVALID_HANDLE_VALUE;
        }

        std::memcpy(o->search, dta, sizeof dta);
        Files::filled(to, dta);
        return h;
    }

    BOOL WINAPI FindNextFileA(HANDLE h, LPWIN32_FIND_DATAA to)
    {
        Object* o = Files::of(h, Object::Find);

        if (!o || !Files::search(nullptr, o->search, true))
        {
            return FALSE;
        }

        Files::filled(to, o->search);
        return TRUE;
    }

    BOOL WINAPI FindClose(HANDLE h)
    {
        Files::remove(h);
        return TRUE;
    }

    UINT WINAPI GetDriveTypeA(LPCSTR root)
    {
        const UINT kind = K16("GETDRIVETYPE")(W(unsigned((root[0] | 32) - 'a'))) & 0xffff;

        return kind ? kind : DRIVE_NO_ROOT_DIR;
    }

    DWORD WINAPI GetLogicalDrives()
    {
        DWORD out = 0;

        for (unsigned i = 0; i < 26; ++i)
        {
            if (K16("GETDRIVETYPE")(W(i)) & 0xffff)
            {
                out |= 1u << i;
            }
        }

        return out;
    }

    BOOL WINAPI GetDiskFreeSpaceA(LPCSTR root, LPDWORD sectors, LPDWORD bytes, LPDWORD freeOnes, LPDWORD all)
    {
        Registers r = {};
        r.ax = 0x3600;
        r.dx = std::uint16_t(root ? (root[0] | 32) - 'a' + 1 : 0);

        Near::dos(r);

        if (r.ax == 0xffff)
        {
            return FALSE;
        }

        *sectors = r.ax;
        *bytes = r.cx;
        *freeOnes = r.bx;
        *all = r.dx;

        return TRUE;
    }

    BOOL WINAPI GetVolumeInformationA(LPCSTR root, LPSTR name, DWORD size, LPDWORD serial, LPDWORD longest,
                                      LPDWORD flags, LPSTR system, DWORD systemSize)
    {
        unsigned char id[32] = {};
        Registers r = {};
        r.ax = 0x6900;
        r.bx = std::uint16_t((root[0] | 32) - 'a' + 1);

        if (!Near::dos(r, id))
        {
            return FALSE;
        }

        if (name && size)
        {
            lstrcpynA(name, "", int(size));
        }

        if (serial)
        {
            std::memcpy(serial, id + 2, 4);
        }

        if (longest)
        {
            *longest = 12;
        }

        if (flags)
        {
            *flags = 0;
        }

        if (system && systemSize)
        {
            lstrcpynA(system, "FAT", int(systemSize));
        }

        return TRUE;
    }

    UINT WINAPI GetWindowsDirectoryA(LPSTR to, UINT size)
    {
        return K16("GETWINDOWSDIRECTORY")(P(to), W(size)) & 0xffff;
    }

    UINT WINAPI GetSystemDirectoryA(LPSTR to, UINT size)
    {
        return K16("GETSYSTEMDIRECTORY")(P(to), W(size)) & 0xffff;
    }

    DWORD WINAPI GetEnvironmentVariableA(LPCSTR name, LPSTR to, DWORD size)
    {
        const char* v = getenv(name);

        if (!v)
        {
            setError(ERROR_ENVVAR_NOT_FOUND);
            return 0;
        }

        const DWORD n = std::strlen(v);

        if (n >= size)
        {
            return n + 1;
        }

        std::memcpy(to, v, n + 1);
        return n;
    }

    DWORD WINAPI GetTempPathA(DWORD size, LPSTR to)
    {
        DWORD n = GetEnvironmentVariableA("TEMP", to, size - 1);

        if (!n)
        {
            n = GetWindowsDirectoryA(to, size - 1);
        }

        if (n && n < size - 1 && to[n - 1] != '\\')
        {
            to[n++] = '\\';
            to[n] = 0;
        }

        return n;
    }

    HMODULE WINAPI GetModuleHandleA(LPCSTR name)
    {
        if (!name)
        {
            return HMODULE(std::uint32_t(Near::boot().instance));
        }

        return HMODULE(library(name));
    }

    HMODULE WINAPI LoadLibraryA(LPCSTR name)
    {
        if (const Exports* e = library(name))
        {
            return HMODULE(e);
        }

        setError(ERROR_MOD_NOT_FOUND);
        return nullptr;
    }

    BOOL WINAPI FreeLibrary(HMODULE)
    {
        return TRUE;
    }

    FARPROC WINAPI GetProcAddress(HMODULE library, LPCSTR name)
    {
        for (const Exports* e : kLibraries)
        {
            if (HMODULE(e) == library && reinterpret_cast<std::uint32_t>(name) > 0xffff)
            {
                return FARPROC(exported(e->dll, name));
            }
        }

        setError(ERROR_PROC_NOT_FOUND);
        return nullptr;
    }

    DWORD WINAPI GetModuleFileNameA(HMODULE, LPSTR to, DWORD size)
    {
        lstrcpynA(to, Near::boot().name, int(size));
        return std::strlen(to);
    }

    DWORD WINAPI GetPrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR none, LPSTR to, DWORD size, LPCSTR file)
    {
        return K16("GETPRIVATEPROFILESTRING")(P(section), P(key), P(none ? none : ""), P(to),
                                              W(size > 0xfff0 ? 0xfff0 : size), P(file)) &
               0xffff;
    }

    BOOL WINAPI WritePrivateProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value, LPCSTR file)
    {
        return K16("WRITEPRIVATEPROFILESTRING")(P(section), P(key), P(value), P(file)) & 0xffff;
    }

    DWORD WINAPI GetProfileStringA(LPCSTR section, LPCSTR key, LPCSTR none, LPSTR to, DWORD size)
    {
        return K16("GETPROFILESTRING")(P(section), P(key), P(none ? none : ""), P(to), W(size)) & 0xffff;
    }

    BOOL WINAPI WriteProfileStringA(LPCSTR section, LPCSTR key, LPCSTR value)
    {
        return K16("WRITEPROFILESTRING")(P(section), P(key), P(value)) & 0xffff;
    }

    void WINAPI GetStartupInfoA(LPSTARTUPINFOA to)
    {
        std::memset(to, 0, sizeof *to);
        to->cb = sizeof *to;
        to->dwFlags = STARTF_USESHOWWINDOW;
        to->wShowWindow = Near::boot().show;
    }

    void WINAPI GetSystemInfo(LPSYSTEM_INFO to)
    {
        std::memset(to, 0, sizeof *to);
        to->dwPageSize = 4096;
        to->dwAllocationGranularity = 65536;
        to->dwNumberOfProcessors = 1;
        to->dwProcessorType = 386;

        const DWORD flags = K16("GETWINFLAGS")();

        to->dwProcessorType = flags & 8 ? PROCESSOR_INTEL_486 : PROCESSOR_INTEL_386;
    }

    void WINAPI GlobalMemoryStatus(LPMEMORYSTATUS to)
    {
        std::uint32_t about[12] = {};

        std::memset(to, 0, sizeof *to);
        to->dwLength = sizeof *to;

        Registers r = {};
        r.ax = 0x500;
        r.es = 0;
        r.es = std::uint16_t(Near::through(about, 2) >> 16);

        Near::dpmi(r);
        to->dwTotalPhys = about[6] == ~0u ? 0 : about[6] * 4096;
        to->dwAvailPhys = about[5] == ~0u ? 0 : about[5] * 4096;
        to->dwAvailPageFile = about[0];
    }

    LPVOID WINAPI VirtualAlloc(LPVOID, SIZE_T size, DWORD, DWORD)
    {
        return Near::memory(size);
    }

    BOOL WINAPI VirtualFree(LPVOID, SIZE_T, DWORD)
    {
        return TRUE;
    }

    BOOL WINAPI VirtualProtect(LPVOID, SIZE_T, DWORD, PDWORD old)
    {
        if (old)
        {
            *old = PAGE_EXECUTE_READWRITE;
        }

        return TRUE;
    }

    SIZE_T WINAPI VirtualQuery(LPCVOID at, PMEMORY_BASIC_INFORMATION to, SIZE_T n)
    {
        std::memset(to, 0, n);
        to->BaseAddress = const_cast<void*>(at);
        to->RegionSize = 4096;
        to->State = MEM_COMMIT;
        to->Protect = PAGE_EXECUTE_READWRITE;
        return sizeof *to;
    }

    // Windows' own memory, for the clipboard only.
    HGLOBAL WINAPI GlobalAlloc(UINT how, SIZE_T n)
    {
        return HGLOBAL(K16("GLOBALALLOC")(W(how), L(n)) & 0xffff);
    }

    LPVOID WINAPI GlobalLock(HGLOBAL h)
    {
        return Near::flat(K16("GLOBALLOCK")(W(h)));
    }

    BOOL WINAPI GlobalUnlock(HGLOBAL h)
    {
        return K16("GLOBALUNLOCK")(W(h)) & 0xffff;
    }

    HGLOBAL WINAPI GlobalFree(HGLOBAL h)
    {
        return HGLOBAL(K16("GLOBALFREE")(W(h)) & 0xffff);
    }

    int WINAPI MultiByteToWideChar(UINT, DWORD, LPCCH from, int n, LPWSTR to, int size)
    {
        if (n < 0)
        {
            n = int(std::strlen(from)) + 1;
        }

        if (!size)
        {
            return n;
        }

        if (n > size)
        {
            setError(ERROR_INSUFFICIENT_BUFFER);
            return 0;
        }

        for (int i = 0; i < n; ++i)
        {
            to[i] = static_cast<unsigned char>(from[i]);
        }

        return n;
    }

    int WINAPI WideCharToMultiByte(UINT, DWORD, LPCWCH from, int n, LPSTR to, int size, LPCCH, LPBOOL)
    {
        if (n < 0)
        {
            n = 1;

            while (from[n - 1])
            {
                ++n;
            }
        }

        if (!size)
        {
            return n;
        }

        if (n > size)
        {
            setError(ERROR_INSUFFICIENT_BUFFER);
            return 0;
        }

        for (int i = 0; i < n; ++i)
        {
            to[i] = from[i] < 256 ? char(from[i]) : '?';
        }

        return n;
    }

    DWORD WINAPI FormatMessageA(DWORD, LPCVOID, DWORD error, DWORD, LPSTR to, DWORD size, va_list*)
    {
        static const struct
        {
            DWORD error;
            const char* text;
        } known[] =
        {
            { 2, "The file is not there" },
            { 3, "The folder is not there" },
            { 4, "Too many files are open" },
            { 5, "Access is denied" },
            { 8, "There is too little memory" },
            { 32, "The file is in use" },
            { 112, "The disk is full" }
        };

        for (const auto& k : known)
        {
            if (k.error == error && size > 40 && size < 0x10000)
            {
                std::strcpy(to, k.text);
                return std::strlen(to);
            }
        }

        return 0;
    }

    UINT WINAPI WinExec(LPCSTR line, UINT show)
    {
        return K16("WINEXEC")(P(line), W(show)) & 0xffff;
    }

    static unsigned s_taskOf(unsigned instance)
    {
        static const Function& first = NEAR16("TOOLHELP", "TASKFIRST");
        static const Function& next = NEAR16("TOOLHELP", "TASKNEXT");
        TaskEntry t = {};
        t.size = sizeof t;

        for (unsigned more = first(P(&t)) & 0xffff; more; more = next(P(&t)) & 0xffff)
        {
            if (t.instance == instance)
            {
                return t.task;
            }
        }

        return 0;
    }

    BOOL WINAPI CreateProcessA(LPCSTR program, LPSTR line, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD,
                               LPVOID, LPCSTR folder, LPSTARTUPINFOA how, LPPROCESS_INFORMATION made)
    {
        char all[256];
        char before[MAX_PATH] = "";
        std::size_t at = 0;
        const char* rest = line ? line : program;

        // no quotes: DOS names have no spaces
        for (bool quoted = false; *rest && at < sizeof all - 1; ++rest)
        {
            if (*rest == '"' && (at == 0 || quoted))
            {
                quoted = !quoted;
                continue;
            }

            all[at++] = *rest;
        }

        all[at] = 0;

        if (folder)
        {
            Registers r = {};
            r.ax = 0x1900;

            Near::dos(r);
            before[0] = char('A' + (r.ax & 255));
            std::strcpy(before + 1, ":\\");
            r = {};
            r.ax = 0x4700;
            r.ds = std::uint16_t(Near::through(before + 3, 2) >> 16);
            Near::dos(r);
            r = {};
            r.ax = 0x0e00;
            r.dx = std::uint16_t((folder[0] | 32) - 'a');
            Near::dos(r);
            lower(folder, 0x3b00);
        }

        const unsigned show = how && how->dwFlags & STARTF_USESHOWWINDOW ? how->wShowWindow : SW_SHOWNORMAL;
        Ending* ends = Near::boot().endings ? static_cast<Ending*>(Near::flat(Near::boot().endings)) : nullptr;

        for (int i = 0; ends && i < kEndings; ++i)
        {
            ends[i] = {}; // numbers are used again
        }

        const unsigned instance = WinExec(all, show);

        if (folder)
        {
            Registers r = {};
            r.ax = 0x0e00;
            r.dx = std::uint16_t(before[0] - 'A');

            Near::dos(r);
            lower(before, 0x3b00);
        }

        if (instance < 32)
        {
            setError(instance == 0 ? ERROR_NOT_ENOUGH_MEMORY : instance);
            return FALSE;
        }

        const unsigned task = s_taskOf(instance);

        std::memset(made, 0, sizeof *made);
        made->dwProcessId = task;
        made->hProcess = Files::add(Object::Program, int(task));

        if (Object* o = task ? nullptr : Files::of(made->hProcess, Object::Program))
        {
            o->code = -1; // it has ended already

            for (int i = 0; ends && i < kEndings; ++i)
            {
                if (ends[i].instance == instance)
                {
                    o->code = ends[i].code;
                }
            }
        }

        return made->hProcess != nullptr;
    }

    HANDLE WINAPI OpenProcess(DWORD, BOOL, DWORD id)
    {
        return id && K16("ISTASK")(W(id)) & 0xffff ? Files::add(Object::Program, int(id)) : nullptr;
    }

    BOOL WINAPI GetExitCodeProcess(HANDLE h, LPDWORD code)
    {
        Object* o = Files::of(h, Object::Program);

        if (!o)
        {
            return FALSE;
        }

        if (o->code == STILL_ACTIVE && !(o->number && K16("ISTASK")(W(unsigned(o->number))) & 0xffff))
        {
            const auto* all =
                Near::boot().endings ? static_cast<const Ending*>(Near::flat(Near::boot().endings)) : nullptr;

            o->code = -1; // never a good end that nobody told

            for (int i = 0; all && o->number && i < kEndings; ++i)
            {
                if (all[i].task == o->number)
                {
                    o->code = all[i].code;
                }
            }
        }

        *code = DWORD(o->code);

        return TRUE;
    }

    DWORD WINAPI WaitForSingleObject(HANDLE h, DWORD time)
    {
        const DWORD began = GetTickCount();
        for (;; Sleep(0))
        {
            DWORD code = 0;
            const Object* event = Files::of(h, Object::Event);
            if (event ? event->number != 0 : !GetExitCodeProcess(h, &code) || code != STILL_ACTIVE)
            {
                return WAIT_OBJECT_0;
            }

            if (time != INFINITE && GetTickCount() - began >= time)
            {
                return WAIT_TIMEOUT;
            }
        }
    }

    BOOL WINAPI TerminateProcess(HANDLE, UINT)
    {
        setError(ERROR_ACCESS_DENIED);
        return FALSE;
    } // it would leave its files open and Windows unsure

    void leave(int code)
    {
        leaveNetwork();
        Near::quit(code);
    }

    void WINAPI ExitProcess(UINT code)
    {
        leave(int(code));

        for (;;)
        {
        }
    }
}

namespace updraft::win16
{

#define OF(NAME) { #NAME, reinterpret_cast<const void*>(&NAME) }
static const Export s_kernel[] =
{
    OF(CloseHandle), OF(CompareFileTime), OF(CopyFileA), OF(CreateDirectoryA), OF(CreateEventA), OF(CreateFileA),
    OF(CreateMutexA), OF(CreateProcessA), OF(DeleteCriticalSection), OF(DeleteFileA), OF(EnterCriticalSection),
    OF(ExitProcess), OF(FindClose), OF(FindFirstFileA), OF(FindNextFileA), OF(FlushFileBuffers), OF(FormatMessageA),
    OF(FreeLibrary), OF(GetComputerNameA), OF(GetCurrentProcess), OF(GetCurrentProcessId), OF(GetCurrentThreadId),
    OF(GetDiskFreeSpaceA), OF(GetDriveTypeA), OF(GetEnvironmentVariableA), OF(GetExitCodeProcess),
    OF(GetFileAttributesA), OF(GetFileInformationByHandle), OF(GetFileType), OF(GetLastError), OF(GetLogicalDrives),
    OF(GetModuleFileNameA), OF(GetModuleHandleA), OF(GetPrivateProfileStringA), OF(GetProcAddress), OF(GetProcessTimes),
    OF(GetProfileStringA), OF(GetStartupInfoA), OF(GetSystemDirectoryA), OF(GetSystemInfo), OF(GetSystemTime),
    OF(GetTempPathA), OF(GetTickCount), OF(GetTimeZoneInformation), OF(GetVersion), OF(GetVolumeInformationA),
    OF(GetWindowsDirectoryA), OF(GlobalAlloc), OF(GlobalFree), OF(GlobalLock), OF(GlobalMemoryStatus), OF(GlobalUnlock),
    OF(InitializeCriticalSection), OF(IsDBCSLeadByte), OF(LeaveCriticalSection), OF(LoadLibraryA), OF(LocalFree),
    OF(MoveFileA), OF(MultiByteToWideChar), OF(OpenProcess), OF(QueryPerformanceCounter), OF(ReadFile),
    OF(RemoveDirectoryA), OF(ResumeThread), OF(SetErrorMode), OF(SetEvent), OF(SetFileAttributesA), OF(SetFilePointer),
    OF(SetFileTime), OF(SetLastError), OF(SetUnhandledExceptionFilter), OF(Sleep), OF(SystemTimeToFileTime),
    OF(TerminateProcess), OF(TlsGetValue), OF(VirtualAlloc), OF(VirtualFree), OF(VirtualLock), OF(VirtualProtect),
    OF(VirtualQuery), OF(VirtualUnlock), OF(WaitForSingleObject), OF(WideCharToMultiByte), OF(WinExec), OF(WriteFile),
    OF(WritePrivateProfileStringA), OF(WriteProfileStringA), OF(lstrcmpiA), OF(lstrcpynA)
};

const Exports kKernel =
{
    "KERNEL32",
    s_kernel,
    sizeof s_kernel / sizeof *s_kernel
};

} // namespace updraft::win16
