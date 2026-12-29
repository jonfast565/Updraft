#pragma once
#include "../boot.h"

extern "C"
{
extern unsigned __cdecl flatCode;
extern unsigned __cdecl flatData;
extern unsigned __cdecl flatFs;
void __far __cdecl call16();
}

struct Registers
{
    unsigned ax, bx, cx, dx, si, di, ds, es, flags;
};

extern "C" long __far __pascal Enter32(int kind, unsigned a, unsigned b, long c, long d);
extern "C" void __far __pascal Start32(unsigned long entry, unsigned long stack);
extern "C" void __far __pascal Interrupt(int number, Registers __far* registers);
