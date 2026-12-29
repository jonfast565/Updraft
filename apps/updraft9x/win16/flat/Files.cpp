#include "Files.h"

#include "Near.h"
#include "Object.h"

#include <cstring>

namespace updraft::win16
{

namespace
{

Object s_objects[40];
constexpr std::uint32_t kFirst = 0x4000; // of the handles

}

HANDLE Files::add(Object::Kind kind, int number)
{
    for (std::uint32_t i = 0; i < sizeof s_objects / sizeof *s_objects; ++i)
    {
        if (s_objects[i].kind == Object::Free)
        {
            s_objects[i].kind = kind;
            s_objects[i].number = number;
            s_objects[i].code = STILL_ACTIVE;
            s_objects[i].first = true;
            return HANDLE(kFirst + i);
        }
    }

    return nullptr;
}

Object* Files::of(HANDLE handle, Object::Kind kind)
{
    const std::uint32_t i = reinterpret_cast<std::uint32_t>(handle) - kFirst;

    return i < sizeof s_objects / sizeof *s_objects && s_objects[i].kind == kind ? &s_objects[i] : nullptr;
}

void Files::remove(HANDLE handle)
{
    const std::uint32_t i = reinterpret_cast<std::uint32_t>(handle) - kFirst;
    if (i < sizeof s_objects / sizeof *s_objects)
    {
        s_objects[i].kind = Object::Free;
    }
}

DWORD Files::error(const Registers& r) // DOS and Win32 have the same numbers here
{
    return r.ax ? r.ax : ERROR_GEN_FAILURE;
}

int Files::open(const char* path, int how, bool make)
{
    Registers r = {};
    r.ax = make ? 0x3c00 : std::uint16_t(0x3d00 | how | (how ? 0x20 : 0x40)); // while it is written, nobody else writes

    if (Near::dos(r, path))
    {
        return r.ax;
    }

    setError(error(r));
    return -1;
}

int Files::read(int file, void* to, unsigned count)
{
    unsigned done = 0;

    while (done < count)
    {
        const unsigned part = count - done > 0xf000 ? 0xf000 : count - done;
        Registers r = {};
        r.ax = 0x3f00;
        r.bx = std::uint16_t(file);
        r.cx = std::uint16_t(part);

        if (!Near::dos(r, static_cast<char*>(to) + done))
        {
            setError(error(r));
            return done ? int(done) : -1;
        }

        done += r.ax;

        if (r.ax < part)
        {
            break;
        }
    }

    return int(done);
}

int Files::write(int file, const void* from, unsigned count)
{
    unsigned done = 0;

    while (done < count)
    {
        const unsigned part = count - done > 0xf000 ? 0xf000 : count - done;
        Registers r = {};
        r.ax = 0x4000;
        r.bx = std::uint16_t(file);
        r.cx = std::uint16_t(part);

        if (!Near::dos(r, static_cast<const char*>(from) + done))
        {
            setError(error(r));
            return -1;
        }

        done += r.ax;

        if (r.ax < part)
        {
            setError(ERROR_DISK_FULL);
            break;
        }
    }

    return int(done);
}

long Files::seek(int file, long to, int from)
{
    Registers r = {};
    r.ax = std::uint16_t(0x4200 | from);
    r.bx = std::uint16_t(file);
    r.cx = std::uint16_t(to >> 16);
    r.dx = std::uint16_t(to);

    if (!Near::dos(r))
    {
        setError(error(r));
        return -1;
    }

    return long(std::uint32_t(r.dx) << 16 | r.ax);
}

bool Files::close(int file)
{
    Registers r = {};
    r.ax = 0x3e00;
    r.bx = std::uint16_t(file);

    return Near::dos(r);
}

bool Files::commit(int file)
{
    Registers r = {};
    r.ax = 0x6800;
    r.bx = std::uint16_t(file);

    return Near::dos(r);
}

FILETIME Files::time(unsigned date, unsigned time)
{
    SYSTEMTIME s = {};
    FILETIME out = {};
    s.wYear = WORD(1980 + (date >> 9));
    s.wMonth = WORD(date >> 5 & 15);
    s.wDay = WORD(date & 31);
    s.wHour = WORD(time >> 11);
    s.wMinute = WORD(time >> 5 & 63);
    s.wSecond = WORD((time & 31) * 2);

    SystemTimeToFileTime(&s, &out);
    return out;
}

// To DOS "*" is only what has no extension.
void Files::everything(const char* pattern, char (&to)[MAX_PATH])
{
    const std::size_t n = std::strlen(lstrcpynA(to, pattern, MAX_PATH - 2));

    if (n && to[n - 1] == '*' && (n == 1 || to[n - 2] == '\\' || to[n - 2] == ':'))
    {
        std::memcpy(to + n, ".*", 3);
    }
}

bool Files::search(const char* pattern, unsigned char* dta, bool next)
{
    Registers r = {};
    r.ax = 0x1a00;
    r.ds = std::uint16_t(Near::through(dta, 1) >> 16); // not the pattern's selector: DOS writes there

    Near::dos(r);

    char all[MAX_PATH] = "";

    if (!next)
    {
        everything(pattern, all);
    }

    r = {};
    r.ax = next ? 0x4f00 : 0x4e00;
    r.cx = 0x37; // folders and hidden ones, too

    if (next ? Near::dos(r) : Near::dos(r, all))
    {
        return true;
    }

    setError(r.ax == ERROR_PATH_NOT_FOUND ? ERROR_PATH_NOT_FOUND : next ? ERROR_NO_MORE_FILES : ERROR_FILE_NOT_FOUND);
    return false;
}

void Files::filled(WIN32_FIND_DATAA* to, const unsigned char* dta)
{
    std::memset(to, 0, sizeof *to);
    to->dwFileAttributes = dta[21];
    to->ftLastWriteTime = time(dta[24] | dta[25] << 8, dta[22] | dta[23] << 8);
    std::memcpy(&to->nFileSizeLow, dta + 26, 4);
    lstrcpynA(to->cFileName, reinterpret_cast<const char*>(dta + 30), 14);
}

} // namespace updraft::win16

using namespace updraft::win16;
