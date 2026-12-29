#include "Near.h"

#include "Arg.h"
#include "Export.h"
#include "Registers.h"

#include <cstring>

extern "C"
{
    Boot s_bootPlace;

    struct __attribute__((packed))
    {
        std::uint32_t offset;
        std::uint16_t selector;
    }

    s_gate;

    void near_call(void* frame);
}
static_assert(__builtin_offsetof(Boot, data) == 44, "door.S has this number");

namespace updraft::win16
{

namespace
{

struct __attribute__((packed)) Frame
{
    std::uint32_t function;
    std::uint16_t words;
    std::uint16_t pointers;
    std::uint32_t result;

    struct __attribute__((packed))
    {
        std::uint32_t linear;
        std::uint16_t word;
        std::uint16_t selector;
    } pointer[8];

    std::uint16_t word[32];
};

static_assert(offsetof(Frame, word) == 76);
constexpr int kBlocks = 200;
std::uint32_t s_block[kBlocks];
int s_blocks = 0;

constexpr int kLibraries = 8;
std::uint16_t s_library[kLibraries]; // those this program had to load
int s_libraries = 0;
int s_inUse = 0; // of the selectors: calls lie inside one another

}

Boot& Near::boot()
{
    return s_bootPlace;
}

std::uint32_t Near::call(std::uint32_t function, const Arg* args, std::size_t count)
{
    Frame f;
    const int before = s_inUse;
    const Boot& b = boot();

    s_gate.offset = b.call16 & 0xffff;
    s_gate.selector = std::uint16_t(b.call16 >> 16);
    f.function = function;
    f.words = f.pointers = 0;

    for (std::size_t i = 0; i < count; ++i)
    {
        const Arg& a = args[i];

        if (a.kind == Arg::Pointer)
        {
            f.pointer[f.pointers++] = { b.linear + a.value, f.words, b.pool[s_inUse++ % (kSelectors - 10)] };
            f.word[f.words++] = 0;
            f.word[f.words++] = 0;
            continue;
        }

        if (a.kind == Arg::Long)
        {
            f.word[f.words++] = std::uint16_t(a.value >> 16);
        }

        f.word[f.words++] = std::uint16_t(a.value);
    }

    near_call(&f);
    s_inUse = before;
    return f.result;
}

std::uint32_t Near::module(const char* name)
{
    const Boot& b = boot();
    static std::uint32_t handle = 0;
    static std::uint32_t load = 0;

    if (!handle)
    {
        const Arg one[] = { W(b.kernel), P("GETMODULEHANDLE") };
        const Arg two[] = { W(b.kernel), P("LOADLIBRARY") };

        handle = call(b.getProc, one, 2);
        load = call(b.getProc, two, 2);
    }

    static bool quiet = false;
    if (!quiet)
    {
        quiet = true;
        K16("SETERRORMODE")(W(0x8001)); // a DLL that isn't there is no reason for a box
    }

    const Arg which[] = { P(name) };
    const std::uint32_t there = call(handle, which, 1) & 0xffff;
    if (there)
    {
        return there;
    }

    char file[16];

    std::strcpy(file, name);
    std::strcat(file, ".DLL");

    const Arg from[] = { P(file) };
    const std::uint32_t loaded = call(load, from, 1) & 0xffff;

    if (loaded <= 32)
    {
        return 0;
    }

    if (s_libraries < kLibraries)
    {
        s_library[s_libraries++] = std::uint16_t(loaded);
    }

    return loaded;
}

std::uint32_t Near::through(const void* p, int which)
{
    const std::uint16_t own = boot().pool[kSelectors - 1 - which];
    const Arg args[] = { W(own), L(boot().linear + reinterpret_cast<std::uint32_t>(p)) };

    call(boot().setBase, args, 2);
    return std::uint32_t(own) << 16;
}

bool Near::dos(Registers& r, const void* path, const void* second)
{
    if (path)
    {
        r.ds = std::uint16_t(through(path, 0) >> 16);
        r.dx = 0;
    }

    if (second)
    {
        r.es = std::uint16_t(through(second, 1) >> 16);
        r.di = 0;
    }

    if (!r.ds)
    {
        r.ds = boot().data;
    }

    if (!r.es)
    {
        r.es = boot().data;
    }

    const Arg args[] = { W(0x21), P(&r) };

    call(boot().interrupts, args, 2);
    return !(r.flags & 1);
}

bool Near::dpmi(Registers& r)
{
    if (!r.ds)
    {
        r.ds = boot().data;
    }

    if (!r.es)
    {
        r.es = boot().data;
    }

    const Arg args[] = { W(0x31), P(&r) };

    call(boot().interrupts, args, 2);
    return !(r.flags & 1);
}

void* Near::flat(std::uint32_t far16)
{
    if (far16 < 0x10000)
    {
        return reinterpret_cast<void*>(far16);
    }

    Registers r = {};
    r.ax = 6;
    r.bx = std::uint16_t(far16 >> 16);

    dpmi(r);
    return reinterpret_cast<void*>((std::uint32_t(r.cx) << 16 | r.dx) + (far16 & 0xffff) - boot().linear);
}

void* Near::memory(std::size_t size)
{
    Registers r = {};
    r.ax = 0x501;
    r.bx = std::uint16_t(size >> 16);
    r.cx = std::uint16_t(size);

    if (s_blocks == kBlocks || !dpmi(r))
    {
        return nullptr;
    }

    s_block[s_blocks++] = std::uint32_t(r.si) << 16 | r.di;
    return reinterpret_cast<void*>((std::uint32_t(r.bx) << 16 | r.cx) - boot().linear);
}

// Windows 3.1 would keep these pieces after the program's end: they belong to all of Windows.
void Near::quit(int code)
{
    while (s_libraries > 0)
    {
        K16("FREELIBRARY")(W(s_library[--s_libraries]));
    }

    while (s_blocks > 0)
    {
        const std::uint32_t handle = s_block[--s_blocks];
        Registers r = {};
        r.ax = 0x502;
        r.si = std::uint16_t(handle >> 16);
        r.di = std::uint16_t(handle);

        dpmi(r);
    }

    const Arg args[] = { W(std::uint32_t(code) & 255) };
    for (;;)
    {
        call(boot().quit, args, 1);
    }
}

// To a file, while UPDTRACE is in the environment (the trials set it).
void Near::trace(const char* text, std::uint32_t n)
{
#ifdef UPDRAFT_TRACE
    static std::uint16_t file = 0;
    char line[160];
    std::size_t at = 0;
    Registers r = {};

    for (; text[at] && at < 120; ++at)
    {
        line[at] = text[at];
    }

    line[at++] = ' ';

    for (int s = 28; s >= 0; s -= 4)
    {
        line[at++] = "0123456789abcdef"[n >> s & 15];
    }

    line[at++] = '\r';
    line[at++] = '\n';

    if (!file)
    {
        char name[] = "C:\\TRACE00.TXT"; // each program its own
        do
        {
            r = {};
            r.ax = 0x5b00;
        } while (!dos(r, name) && (++name[9] <= '9' || (name[9] = '0', ++name[8] <= '9')));

        file = r.ax;
    }

    r = {};
    r.ax = 0x4000;
    r.bx = file;
    r.cx = std::uint16_t(at);
    dos(r, line);
    r = {};
    r.ax = 0x6800;
    r.bx = file;
    dos(r);
#else
    (void)text;
    (void)n;
#endif
}

} // namespace updraft::win16
