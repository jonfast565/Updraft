// How the 32-bit side calls 16-bit Windows: every argument says what it is, and a pointer goes through a selector of its own.
#pragma once
#include "../boot.h"

#include <cstddef>

namespace updraft::win16
{

struct Arg
{
    enum Kind : std::uint8_t { Word, Long, Pointer };

    Kind kind;
    std::uint32_t value;
};

inline Arg W(std::uint32_t v) { return { Arg::Word, v }; }
inline Arg W(const void* v) { return { Arg::Word, reinterpret_cast<std::uint32_t>(v) }; }
inline Arg L(std::uint32_t v) { return { Arg::Long, v }; }
inline Arg P(const void* v) // a small number stays one: a resource, or nothing
{
    const auto n = reinterpret_cast<std::uint32_t>(v);

    return { n < 0x10000 ? Arg::Long : Arg::Pointer, n };
}

struct Registers
{
    std::uint16_t ax, bx, cx, dx, si, di, ds, es, flags;
};

// One function of Windows, found the first time it is called.
class Function
{
public:
    constexpr Function(const char* module, const char* name) : m_module(module), m_name(name) {}

    template <typename... A>
    std::uint32_t operator()(A... args) const
    {
        const Arg all[sizeof...(A) + 1] = { args... };

        return go(all, sizeof...(A));
    }

    bool there() const { return find() != 0; }

private:
    std::uint32_t find() const;
    std::uint32_t go(const Arg* args, std::size_t count) const;

    const char* m_module;
    const char* m_name;
    mutable std::uint32_t m_at = 0;
};

class Near
{
public:
    static Boot& boot();
    static std::uint32_t call(std::uint32_t function, const Arg* args, std::size_t count);
    static bool dos(Registers& r, const void* path = nullptr, const void* second = nullptr); // DS:DX, ES:DI
    static bool dpmi(Registers& r);
    static void* flat(std::uint32_t far16); // what a pointer of Windows points to
    static std::uint32_t through(const void* p, int which); // for Windows, until the next with the same number: 0 and 1 DOS, 2 a moment, 3 to 9 a dialog
    static void* memory(std::size_t size);   // whole pieces from Windows
    [[noreturn]] static void quit(int code); // gives everything back
    static std::uint32_t module(const char* name);
    static void trace(const char* text, std::uint32_t n = 0);
};

#define NEAR16(MODULE, NAME) ([]() -> const Function& { static const Function f(MODULE, NAME); return f; }())
#define K16(NAME) NEAR16("KERNEL", NAME)
#define U16(NAME) NEAR16("USER", NAME)
#define G16(NAME) NEAR16("GDI", NAME)

struct Export
{
    const char* name;
    const void* at;
};

struct Exports
{
    const char* dll;
    const Export* first;
    std::size_t count;
};

extern const Exports kKernel, kUser, kGdi, kCrt, kVersion, kDialogs, kSockets, kControls;

const void* exported(const char* dll, const char* name);
void standardFiles();

} // namespace updraft::win16
