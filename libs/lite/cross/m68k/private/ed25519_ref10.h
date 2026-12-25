#pragma once
/* Stands before libsodium's header of this name when it is compiled for a 68K Mac. Everything is libsodium's, but for the multiplication in
   the field, on which a signature spends nearly all its time: these do it 16 bits at a time, which is what a 68000 can. */
#define fe25519_mul fe25519_mul_plain
#define fe25519_sq fe25519_sq_plain
#define fe25519_sq2 fe25519_sq2_plain
#include_next "private/ed25519_ref10.h"
#undef fe25519_mul
#undef fe25519_sq
#undef fe25519_sq2

void updraft_fe_mul(fe25519 h, const fe25519 f, const fe25519 g);
void updraft_fe_sq(fe25519 h, const fe25519 f);
#define fe25519_mul updraft_fe_mul
#define fe25519_sq updraft_fe_sq
static inline void fe25519_sq2(fe25519 h, const fe25519 f)
{
    updraft_fe_sq(h, f);
    fe25519_add(h, h, h);
}
