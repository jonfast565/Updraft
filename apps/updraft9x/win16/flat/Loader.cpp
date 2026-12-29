// Puts the 32-bit program into memory, as Windows 95 would, and starts it.
#include "Controls.h"
#include "Files.h"

#include <cstring>

extern "C" char* _acmdln_dll;

namespace updraft::win16
{

std::uint32_t fromWindows(std::uint32_t kind, std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);

namespace
{

std::uint32_t s_thread[64]; // what fs shows: the chain of handlers, the stack's ends, itself at 0x18

class Loader
{
public:
    static bool run();

private:
    static char* load(const IMAGE_NT_HEADERS32& head, const IMAGE_SECTION_HEADER* parts);
    static void move(char* at, const IMAGE_NT_HEADERS32& head);
    static bool link(char* at, const IMAGE_NT_HEADERS32& head);
    static bool fail(const char* why, const char* what = "");
};

bool Loader::fail(const char* why, const char* what)
{
    char text[160];

    std::strcpy(text, why);
    lstrcpynA(text + std::strlen(text), what, 60);
    MessageBoxA(nullptr, text, "Updraft", MB_OK | MB_ICONSTOP);
    return false;
}

char* Loader::load(const IMAGE_NT_HEADERS32& head, const IMAGE_SECTION_HEADER* parts)
{
    const Boot& b = Near::boot();
    auto* at = static_cast<char*>(Near::memory(head.OptionalHeader.SizeOfImage));

    if (!at)
    {
        return nullptr;
    }

    std::memset(at, 0, head.OptionalHeader.SizeOfImage);

    for (int i = 0; i < head.FileHeader.NumberOfSections; ++i)
    {
        const IMAGE_SECTION_HEADER& p = parts[i];
        const int size = int(p.SizeOfRawData);

        if (size == 0 || (p.Characteristics & IMAGE_SCN_CNT_UNINITIALIZED_DATA))
        {
            continue;
        }

        Files::seek(b.file, long(b.programAt + p.PointerToRawData), 0);

        if (Files::read(b.file, at + p.VirtualAddress, unsigned(size)) != size)
        {
            return nullptr;
        }
    }

    return at;
}

void Loader::move(char* at, const IMAGE_NT_HEADERS32& head)
{
    const IMAGE_DATA_DIRECTORY& all = head.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    const std::uint32_t by = reinterpret_cast<std::uint32_t>(at) - head.OptionalHeader.ImageBase;

    for (std::uint32_t done = 0; done < all.Size;)
    {
        const auto* block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(at + all.VirtualAddress + done);
        const auto* entry = reinterpret_cast<const std::uint16_t*>(block + 1);

        if (block->SizeOfBlock < sizeof *block)
        {
            break;
        }

        for (std::uint32_t n = (block->SizeOfBlock - sizeof *block) / 2; n; --n, ++entry)
        {
            if (*entry >> 12 == IMAGE_REL_BASED_HIGHLOW)
            {
                *reinterpret_cast<std::uint32_t*>(at + block->VirtualAddress + (*entry & 0xfff)) += by;
            }
        }

        done += block->SizeOfBlock;
    }
}

#ifdef UPDRAFT_TRACE
extern "C" void traceCall(const char* name, const std::uint32_t* stack)
{
    static int count = 0;

    if (++count < UPDRAFT_TRACE)
    {
        Near::trace(name, stack[1]);
    }
}

// Before each function its name is written down.
std::uint32_t watched(const char* dll, const char* name, const void* to)
{
    static const char* const often = " malloc free memcpy memmove memset memcmp strlen strcmp memchr _errno isspace isdigit isalnum tolower toupper islower isupper __mb_cur_max_dll _acmdln_dll _iob _commode_dll _fmode_dll "
                                     "EnterCriticalSection LeaveCriticalSection InitializeCriticalSection GetLastError ";
    const char* found = std::strstr(often, name);
    static unsigned char* room = nullptr;

    (void)dll;

    if (found && found[-1] == ' ' && found[std::strlen(name)] == ' ')
    {
        return reinterpret_cast<std::uint32_t>(to);
    }

    if (!room)
    {
        room = static_cast<unsigned char*>(Near::memory(0x4000));
    }

    unsigned char* c = room;
    const auto put = [&c](std::uint32_t v) { std::memcpy(c, &v, 4); c += 4; };
    *c++ = 0x60;                                    // pusha
    *c++ = 0x8d; *c++ = 0x44; *c++ = 0x24; *c++ = 32; // lea eax,[esp+32]
    *c++ = 0x50;
    *c++ = 0x68; put(reinterpret_cast<std::uint32_t>(name));
    *c++ = 0xe8; put(reinterpret_cast<std::uint32_t>(&traceCall) - reinterpret_cast<std::uint32_t>(c) - 4);
    *c++ = 0x83; *c++ = 0xc4; *c++ = 8;
    *c++ = 0x61;
    *c++ = 0xe9; put(reinterpret_cast<std::uint32_t>(to) - reinterpret_cast<std::uint32_t>(c) - 4);
    room = c;
    return reinterpret_cast<std::uint32_t>(c - 25);
}
#else
std::uint32_t watched(const char*, const char*, const void* to)
{
    return reinterpret_cast<std::uint32_t>(to);
}
#endif

bool Loader::link(char* at, const IMAGE_NT_HEADERS32& head)
{
    const std::uint32_t where = head.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;

    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(at + where); d->Name; ++d)
    {
        for (auto* slot = reinterpret_cast<std::uint32_t*>(at + d->FirstThunk); *slot; ++slot)
        {
            const char* name = at + *slot + 2;
            const void* to = exported(at + d->Name, name);

            if (!to)
            {
                return fail("Windows 3.1 has no ", name);
            }

            *slot = watched(at + d->Name, name, to);
        }
    }

    return true;
}

bool Loader::run()
{
    static char first[0x400];
    static char line[300];
    const Boot& b = Near::boot();
    const Arg base[] = { W(b.fs), L(b.linear + reinterpret_cast<std::uint32_t>(s_thread)) };

    s_thread[0] = ~0u;
    s_thread[1] = kFlatAt;
    s_thread[2] = 0;
    s_thread[6] = reinterpret_cast<std::uint32_t>(s_thread);
    Near::call(b.setBase, base, 2);
    asm volatile("fninit");
    standardFiles();
    std::strcpy(line, b.name);
    std::strcat(line, " ");
    std::strcat(line, b.line);
    _acmdln_dll = line;

    Near::trace("program at", b.programAt);
    Near::trace("file", b.file);
    Near::trace("seek", std::uint32_t(Files::seek(b.file, long(b.programAt), 0)));
    Near::trace("read", std::uint32_t(Files::read(b.file, first, sizeof first)));
    Near::trace("begins", *reinterpret_cast<std::uint32_t*>(first));

    const auto at = std::uint32_t(reinterpret_cast<IMAGE_DOS_HEADER*>(first)->e_lfanew);

    if (at > sizeof first - 0x200 || std::memcmp(first + at, "PE\0", 4) != 0)
    {
        return fail("This program is damaged. Copy it again.");
    }

    const auto& head = *reinterpret_cast<IMAGE_NT_HEADERS32*>(first + at);
    char* image = load(head, reinterpret_cast<IMAGE_SECTION_HEADER*>(first + at + sizeof head));

    if (!image)
    {
        return fail("There is too little memory for Updraft.");
    }

    move(image, head);

    if (!link(image, head))
    {
        return false;
    }

    Controls::setUp();
    Near::trace("start", head.OptionalHeader.AddressOfEntryPoint);
    reinterpret_cast<void (*)()>(image + head.OptionalHeader.AddressOfEntryPoint)();
    return true;
}

}

} // namespace updraft::win16

extern "C" std::uint32_t fromNear(const std::uint32_t* args)
{
    using namespace updraft::win16;

    if (args[0] == 0)
    {
        Near::quit(Loader::run() ? 0 : 1);
    }

    return fromWindows(args[0], args[1], args[2], args[3], args[4]);
}
