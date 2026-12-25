#pragma once

namespace updraft::legacy {

// Windows 95 and Mac OS 9 have no random source that is fit for signing keys, and the small client makes none: it only checks
// signatures. (What a https connection needs comes from legacy::RandomPool, and Mbed TLS uses it, not libsodium.) libsodium still wants a source before it starts, so it gets one that is plainly not random. LegacyCore.cmake
// builds libsodium without any other, and tools/oldsystems/check_no_keys.py proves that nothing which makes a key is in a program.
class NoRandom {
public:
    static void install();   // first thing in main()
};

} // namespace updraft::legacy
