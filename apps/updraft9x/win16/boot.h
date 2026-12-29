// What the 16-bit side tells the 32-bit one when it starts it; both are compiled with this.
#pragma once

#ifdef __WATCOMC__
typedef unsigned short Word16;
typedef unsigned long Word32;
typedef void __far* Far16;
#else
#include <cstdint>
typedef std::uint16_t Word16;
typedef std::uint32_t Word32;
typedef std::uint32_t Far16;
#endif

enum
{
    kSelectors = 48,
    kEndings = 16
};

// How a program ended, of the last ones.
struct Ending
{
    Word16 task;
    Word16 instance;
    Word16 code;
};

const Word32 kFlatAt = 0x40000; // the stack is below it

#pragma pack(push, 1)

struct Boot
{
    Word32 linear; // where the 32-bit side's address 0 is
    Far16 call16;
    Far16 getProc;
    Far16 interrupts;
    Far16 setBase;
    Far16 window;
    Far16 dialog;
    Far16 each;
    Far16 dde;
    Far16 quit;
    Word16 kernel;
    Word16 instance;
    Word16 data; // door.S knows its place
    Word16 fs;
    Word16 file; // this program's own, open
    Word16 show;
    Word32 programAt;
    Word32 programSize;
    Word32 windows;
    Word16 selectors;
    Word16 pool[kSelectors];
    char line[128];
    char name[144];
    Far16 endings; // Ending[kEndings]; 0: this Windows can't say
};

#pragma pack(pop)
