#pragma once
// StuffIt's ways to pack a fork. Each unpacks until the writer has all of it; false = the packed bytes make no sense.
#include "Fork.h"

namespace updraft::legacy::stuffit {

class Stored { public: static bool unpack(PackedFork &in, ForkWriter &out); };      // method 0
class Rle90 { public: static bool unpack(PackedFork &in, ForkWriter &out); };       // 1: 0x90 and a count repeat a byte
class Lzw { public: static bool unpack(PackedFork &in, ForkWriter &out); };         // 2: as Unix's compress, up to 14 bits
class Huffman { public: static bool unpack(PackedFork &in, ForkWriter &out); };     // 3
class Method13 { public: static bool unpack(PackedFork &in, ForkWriter &out); };    // 13: copies within 64 KB, three Huffman codes
class Arsenic { public: static bool unpack(PackedFork &in, ForkWriter &out); };     // 15: Burrows-Wheeler and arithmetic coding

} // namespace updraft::legacy::stuffit
