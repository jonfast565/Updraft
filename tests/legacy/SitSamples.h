// +--------------------------------------------------------------------------------------------------+
// | File:        SitSamples.h                                                                        |
// | Description: StuffIt archives and packed bytes of each method, for the unpacking and fuzz tests. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Archives and packed bytes for tst_stuffit and tst_fuzz_legacy. The samples of the older methods are from a small
// encoder and Unix's compress; unar 1.10.7 reads every one of them the same way.
#include "updraft/base/Crypto.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace updraft::test
{

struct SitSamples
{
    struct Packed
    {
        int method;
        const char* name;
        const char* base64;
    };

    // What all of kPacked unpack to: 3492 bytes with repeats near and far, and the byte that marks a repeat.
    static std::string plain()
    {
        std::string out;

        std::uint32_t x = 7;
        for (int i = 0; i < 120; ++i)
        {
            x = (x * 1103515245u + 12345u) & 0x7fffffffu;
            out += std::to_string(i) + " signed update " + std::to_string(x >> 16 & 1023) + "\r";

            if (i % 10 != 0)
            {
                continue;
            }

            out += std::string(3, char(0x90)) + std::string(std::size_t(20 + i), '=');
            out += { char(x >> 8 & 255), char(x >> 16 & 255), '\0' };
        }

        return out;
    }

    static std::string bytes(const char* base64) { return *base::Crypto::fromBase64Up(base64, 1 << 20); }

    // DropStuff 6.0 on Mac OS 9.2 made this one from our own test application (apps/updraft-macos9/test/testsetup.c):
    // StuffIt 5, method 15.
    static constexpr const char* kDemoData = "6fede8eb0e3f34570aadf8f9ec1cf4a8f267fdb5cf3a5c317e22275e868906dd";
    static constexpr const char* kDemoResources =
        "3b2e3f7c9463d2fe320c4423d7a067dd202c795a1d3a3b5e3130c5a966300a6a"; // SHA-256
    static constexpr const char* kDemo =
        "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";

    static inline const std::vector<Packed> kPacked =
    {
        {
            1,
            "rle90",
            "MCBzaWduZWQgdXBkYXRlIDEwOA2QAJAAkAA9kBRVbAAxIHNpZ25lZCB1cGRhdGUgNTkwDTIgc2lnbmVkIHVwZGF0ZSA2MjgNMyBzaWduZWQgdXBkYXRlIDE0"
            "Ng00IHNpZ25lZCB1cGRhdGUgNzg3DTUgc2lnbmVkIHVwZGF0ZSAyOTMNNiBzaWduZWQgdXBkYXRlIDI5MA03IHNpZ25lZCB1cGRhdGUgNDYNOCBzaWduZWQg"
            "dXBkYXRlIDgxNw05IHNpZ25lZCB1cGRhdGUgNjczDTEwIHNpZ25lZCB1cGRhdGUgOTczDZAAkACQAD2QHijNADExIHNpZ25lZCB1cGRhdGUgNzg3DTEyIHNp"
            "Z25lZCB1cGRhdGUgOTU4DTEzIHNpZ25lZCB1cGRhdGUgMjc0DTE0IHNpZ25lZCB1cGRhdGUgNzQ5DTE1IHNpZ25lZCB1cGRhdGUgMzIyDTE2IHNpZ25lZCB1"
            "cGRhdGUgODczDTE3IHNpZ25lZCB1cGRhdGUgMTAyDTE4IHNpZ25lZCB1cGRhdGUgNzE4DTE5IHNpZ25lZCB1cGRhdGUgMjkyDTIwIHNpZ25lZCB1cGRhdGUg"
            "MjUyDZAAkACQAD2QKGH8ADIxIHNpZ25lZCB1cGRhdGUgMzUNMjIgc2lnbmVkIHVwZGF0ZSA5ODMNMjMgc2lnbmVkIHVwZGF0ZSA5ODYNMjQgc2lnbmVkIHVw"
            "ZGF0ZSA2NTMNMjUgc2lnbmVkIHVwZGF0ZSAyODgNMjYgc2lnbmVkIHVwZGF0ZSA5MTkNMjcgc2lnbmVkIHVwZGF0ZSA4NjUNMjggc2lnbmVkIHVwZGF0ZSA4"
            "NzQNMjkgc2lnbmVkIHVwZGF0ZSA3NzQNMzAgc2lnbmVkIHVwZGF0ZSA2NjENkACQAJAAPZAyL5UAMzEgc2lnbmVkIHVwZGF0ZSA2MjINMzIgc2lnbmVkIHVw"
            "ZGF0ZSAxOTQNMzMgc2lnbmVkIHVwZGF0ZSAzOTQNMzQgc2lnbmVkIHVwZGF0ZSA3MjQNMzUgc2lnbmVkIHVwZGF0ZSA1MTUNMzYgc2lnbmVkIHVwZGF0ZSAy"
            "NzUNMzcgc2lnbmVkIHVwZGF0ZSAzNjANMzggc2lnbmVkIHVwZGF0ZSA4MDgNMzkgc2lnbmVkIHVwZGF0ZSAyMTINNDAgc2lnbmVkIHVwZGF0ZSA1OTkNkACQ"
            "AJAAPZA861cANDEgc2lnbmVkIHVwZGF0ZSAyODYNNDIgc2lnbmVkIHVwZGF0ZSA4MjgNNDMgc2lnbmVkIHVwZGF0ZSA5Mw00NCBzaWduZWQgdXBkYXRlIDc1"
            "MA00NSBzaWduZWQgdXBkYXRlIDM2Ng00NiBzaWduZWQgdXBkYXRlIDk0DTQ3IHNpZ25lZCB1cGRhdGUgOTYwDTQ4IHNpZ25lZCB1cGRhdGUgMzMwDTQ5IHNp"
            "Z25lZCB1cGRhdGUgNDAxDTUwIHNpZ25lZCB1cGRhdGUgNzg1DZAAkACQAD2QRnkRADUxIHNpZ25lZCB1cGRhdGUgOTUNNTIgc2lnbmVkIHVwZGF0ZSA2MDUN"
            "NTMgc2lnbmVkIHVwZGF0ZSA4MjcNNTQgc2lnbmVkIHVwZGF0ZSAzMzcNNTUgc2lnbmVkIHVwZGF0ZSA2Mg01NiBzaWduZWQgdXBkYXRlIDcwNg01NyBzaWdu"
            "ZWQgdXBkYXRlIDU5NQ01OCBzaWduZWQgdXBkYXRlIDQyMA01OSBzaWduZWQgdXBkYXRlIDUzNA02MCBzaWduZWQgdXBkYXRlIDY4NQ2QAJAAkAA9kFCtrQA2"
            "MSBzaWduZWQgdXBkYXRlIDExMA02MiBzaWduZWQgdXBkYXRlIDc0MQ02MyBzaWduZWQgdXBkYXRlIDgyNA02NCBzaWduZWQgdXBkYXRlIDE0OA02NSBzaWdu"
            "ZWQgdXBkYXRlIDE3DTY2IHNpZ25lZCB1cGRhdGUgMjA4DTY3IHNpZ25lZCB1cGRhdGUgODA4DTY4IHNpZ25lZCB1cGRhdGUgNpADDTY5IHNpZ25lZCB1cGRh"
            "dGUgOTMxDTcwIHNpZ25lZCB1cGRhdGUgMzMyDZAAkACQAD2QWqJMADcxIHNpZ25lZCB1cGRhdGUgMjQ1DTcyIHNpZ25lZCB1cGRhdGUgNzA0DTczIHNpZ25l"
            "ZCB1cGRhdGUgNTINNzQgc2lnbmVkIHVwZGF0ZSA2MzYNNzUgc2lnbmVkIHVwZGF0ZSA2MDENNzYgc2lnbmVkIHVwZGF0ZSA0NTgNNzcgc2lnbmVkIHVwZGF0"
            "ZSAxMDA4DTc4IHNpZ25lZCB1cGRhdGUgMzg4DTc5IHNpZ25lZCB1cGRhdGUgMTQ5DTgwIHNpZ25lZCB1cGRhdGUgMjQzDZAAkACQAD2QZCTzADgxIHNpZ25l"
            "ZCB1cGRhdGUgOTcNODIgc2lnbmVkIHVwZGF0ZSA1MzkNODMgc2lnbmVkIHVwZGF0ZSA3NzkNODQgc2lnbmVkIHVwZGF0ZSA1OTINODUgc2lnbmVkIHVwZGF0"
            "ZSAxMDQNODYgc2lnbmVkIHVwZGF0ZSA3MjUNODcgc2lnbmVkIHVwZGF0ZSA5MjANODggc2lnbmVkIHVwZGF0ZSA0DTg5IHNpZ25lZCB1cGRhdGUgNTA1DTkw"
            "IHNpZ25lZCB1cGRhdGUgNTU4DZAAkACQAD2QbgYuADkxIHNpZ25lZCB1cGRhdGUgMTgzDTkyIHNpZ25lZCB1cGRhdGUgNTUzDTkzIHNpZ25lZCB1cGRhdGUg"
            "OTIxDTk0IHNpZ25lZCB1cGRhdGUgODUNOTUgc2lnbmVkIHVwZGF0ZSAzNDMNOTYgc2lnbmVkIHVwZGF0ZSA4ODkNOTcgc2lnbmVkIHVwZGF0ZSA0MDkNOTgg"
            "c2lnbmVkIHVwZGF0ZSA0NDYNOTkgc2lnbmVkIHVwZGF0ZSA2MzINMTAwIHNpZ25lZCB1cGRhdGUgMTkyDZAAkACQAD2QeIvAADEwMSBzaWduZWQgdXBkYXRl"
            "IDc4NA0xMDIgc2lnbmVkIHVwZGF0ZSA2MTQNMTAzIHNpZ25lZCB1cGRhdGUgNjQ3DTEwNCBzaWduZWQgdXBkYXRlIDc3MA0xMDUgc2lnbmVkIHVwZGF0ZSA2"
            "NjUNMTA2IHNpZ25lZCB1cGRhdGUgNDg1DTEwNyBzaWduZWQgdXBkYXRlIDYzOQ0xMDggc2lnbmVkIHVwZGF0ZSAxMDgNMTA5IHNpZ25lZCB1cGRhdGUgNzIy"
            "DTExMCBzaWduZWQgdXBkYXRlIDUzDZAAkACQAD2QgsE1ADGQAyBzaWduZWQgdXBkYXRlIDE4OA0xMTIgc2lnbmVkIHVwZGF0ZSAxMDE5DTExMyBzaWduZWQg"
            "dXBkYXRlIDY1NQ0xMTQgc2lnbmVkIHVwZGF0ZSA4MzYNMTE1IHNpZ25lZCB1cGRhdGUgNDEzDTExNiBzaWduZWQgdXBkYXRlIDEwMDYNMTE3IHNpZ25lZCB1"
            "cGRhdGUgMjI2DTExOCBzaWduZWQgdXBkYXRlIDMxNQ0xMTkgc2lnbmVkIHVwZGF0ZSA0ODEN"
        },
        {
            2,
            "lzw",
            "MEDMSXPGTRkyIOrAIROGThkQMWDgaACpYo+LGDNq1FiFDYAYAgkaRKiQoUMQNXLAaCAjZMGDCRc2fGhDxsQZLkfGNPkwBg0bDWjkhFlyJogbOG40qDGUpMyT"
            "MnLMaGCj6U6jUVfesFr05M8GOLg+fYgjhtIcYnmCsHFjasS0RnO0pWhxo927d1E0+why4EunapEqjdHSr86uD3PUmBgDp2GiY0HIuEGjgU+4JynnsMz0MWCj"
            "M2TIsFzV89WTSd1uNY0YIozRMcKyjnwjtmW0s9VGHS0jYG6sNUZXhIS3uPHiYfgBkNFXJGS1M2qwLOz888kcOKbKcFz9dGIcQGUI/X3SRg3tnbu3tjlRRmn1"
            "kXPE2DwZM1nzLGXDV5u0clT7R1HWwAy+7WeUDTbEQBdxxzXoYHEvVALADM395d1aog1InYWtzVfZDNxxGNkMOXw4noGZiTdgeiKqVUMM0s3wXotY3RDjaig+"
            "JONKM+hHI2oSDYhbjpIRFlSBPz6U0mbDPejkk8etcwUANFR4WGQ2AUXDhlfyZ1NQIXYZ11Q0nJjkUTWsRAOLYp4ko5YztplYZTTgeGYONqjpo5wggKjmkGfS"
            "AIOCaQKIlHRNQqnoosflEQEALwKo2FJcPncgDNKdByAOky1lJp8gKlUDm5aWN1oNcZb60A0wAFWDnXymlOmeqoKw5UopAXheZXkCaAMOiNbF6LDEHtdKKwAk"
            "CGAMEVFVqXWrVklVmLVyyuuntfo0kXnLKoUggL1tC2u1Qf7qK4JUAcqnVAqyCiCIwglb7Lz0HicKEwDUBu6aDdzw7IWsVtaWrqNR5quM/ZIK7VqD9pvqwmtO"
            "dMO4C0cUJFLv4iCxutnSsBkOSPIp3lSJ1mvyyQ6SMA8AZUmqFKe6kggWtQtP/DG2C6c0GrDLwlAZeIbKIF1SkvYGFq0Qg8Vxzpg2oJKuiy2I8tRUP2mACwDI"
            "t2x2Tv/b2qhTSVW0giVuKp1i79IQ9sMXaryZXAAK+jbSF5YJVA5LX2hDaJbBEHK2OcTLYNWEF+7kIsB8NKihOFQWkdeRJeg4DDTrXWffOAPMat8K641fRGy3"
            "RgOwfVOst8wR0d1hkBHl3Zq/sL1FnpIky2v47bg/GEwNfFmZrcaWEdbzfMFX3pp50jGbeWvZAcVs56I3FnzokVnsvFnguhe86iPCGLzrkY2uIA=="
        },
        {
            3,
            "huffman",
            "J6kCyWUIbMU4sJZ7St1wFzui6phMhM5oms2JvOWQIAa3gOCg0RCSShLpeUyqqvbBecWyuiOb63z/myxWlnZau08uo7Sh998AAAAAAH9f7/kVitLOy1dp5dde"
            "7Q3WK0s7LV2nl13vKHCxWlnZau08uo89w5WK0s7LV2nl15LyHSxWlnZau08ut/eIdrFaWdlq7Ty6392h4sVpZ2WrtPLrnuElitLOy1dp5dSj5D1YrSzstXae"
            "XXfnEI7LFaWdlq7Ty6984h998AAAAAAAAAB/H/n5GKxWlnZau08uvJeQjusVpZ2WrtPLr3qUI8LFaWdlq7Ty6385hHlYrSzstXaeXXnPsI9LFaWdlq7Ty643"
            "3hHtYrSzstXaeXUvOIR8WK0s7LV2nl1HbeEZLFaWdlq7Ty68jKEfVitLOy1dp5db+7w32WK0s7LV2nl1v1vD774AAAAAAAAAAAAAn//83isVpZ2WrtPLrjqG"
            "+6xWlnZau08uvZcQ34WK0s7LV2nl17LuG/KxWlnZau08uu+uIb9LFaWdlq7Ty63lKG/axWlnZau08uvY+w38WK0s7LV2nl1LvqG8litLOy1dp5dS85hv6sVp"
            "Z2WrtPLrzzmHGyxWlnZau08uu+4w+++AAAAAAAAAAAAAAAAD+f+vziKxWlnZau08uu994cbrFaWdlq7Ty6j7zDjhYrSzstXaeXXHvMOOVitLOy1dp5deb8w4"
            "6WK0s7LV2nl11HqHHaxWlnZau08ut/OoceLFaWdlq7Ty6472hxJYrSzstXaeXUtpQ49WK0s7LV2nl1vHeHOyxWlnZau08uuvfYfffAAAAAAAAAAAAAAAAAAA"
            "Af9/t+cxWK0s7LV2nl1vLuHO6xWlnZau08upbyhzwsVpZ2WrtPLr3iHPKxWlnZau08uvOtoc9LFaWdlq7Ty6477hz2sVpZ2WrtPLr3mHPixWlnZau08uve9o"
            "cyWK0s7LV2nl1xxtDn1YrSzstXaeXXO0YdbLFaWdlq7Ty68l1D774AAAAAAAAAAAAAAAAAAAAAAA/x+/86isVpZ2WrtPLr3qHW6xWlnZau08uu9uodcLFaWd"
            "lq7Ty6lv5DrlYrSzstXaeXXHHkOulitLOy1dp5dd7w67WK0s7LV2nl15t3DrxYrSzstXaeXXXvUOpLFaWdlq7Ty6532h16sVpZ2WrtPLrrjmHeyxWlnZau08"
            "uu5dQ+++AAAAAAAAAAAAAAAAAAAAAAAAAAD9P0/O4rFaWdlq7Ty6jHaHe6xWlnZau08uvOYw74WK0s7LV2nl1LfmHfKxWlnZau08uo8yh30sVpZ2WrtPLqPk"
            "O+1itLOy1dp5db7Sh34sVpZ2WrtPLqW0odyWK0s7LV2nl1333Dv1YrSzstXaeXXvEYebLFaWdlq7Ty6443h998AAAAAAAAAAAAAAAAAAAAAAAAAAAAAB/v+n"
            "55FYrSzstXaeXW/PUPN1itLOy1dp5debcw84WK0s7LV2nl11vDzlYrSzstXaeXXfHcPOlitLOy1dp5dd7Rh52sVpZ2WrtPLrnqUPPFitLOy1dp5dR22lDySx"
            "WlnZau08uuJSh56sVpZ2WrtPLqPPsJbLFaWdlq7Ty6354h998AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAfw/9+SisVpZ2WrtPLr3yEt1itLOy1dp5ddcewl"
            "wsVpZ2WrtPLrzz2EuVitLOy1dp5dde7wl0sVpZ2WrtPLqO3MJdrFaWdlq7Ty6836hLxYrSzstXaeXXu+0JSWK0s7LV2nl1zCXqxWlnZau08uutuoe7LFaWdl"
            "q7Ty666lD774AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAP3fy/PYrFaWdlq7Ty6jLiHu6xWlnZau08uuuuIe8LFaWdlq7Ty693jD3lYrSzstXaeXUuoe9"
            "LFaWdlq7Ty6454h72sVpZ2WrtPLqUvYe+LFaWdlq7Ty6529h7JYrSzstXaeXXPPcPfVitLOy1dp5dd8bwjtssVpZ2WrtPLqPu8PvvgAAAAAAAAAAAAAAAAAA"
            "AAAAAAAAAAAAAAAAAAAAAP8/r+R2isVpZ2WrtPLryXMI7brFaWdlq7Ty67jzCO3CxWlnZau08uu+fIR25WK0s7LV2nl155tCO3SxWlnZau08uu++oR27WK0s"
            "7LV2nl1zLqEdvFitLOy1dp5dd8ewjtJYrSzstXaeXUdpQjt6sVpZ2WrtPLrzfeEY7LFaWdlq7Ty664h998AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
            "AAAAAft1+RjFYrSzstXaeXUZShGO6xWlnZau08uo7R9hGPCxWlnZau08uu+uoRjysVpZ2WrtPLqXHcIx6WK0s7LV2nl1zHiEY9rFaWdlq7Ty6jtt3CMfFitL"
            "Oy1dp5db79wjGSxWlnZau08uuI9QjH1YrSzstXaeXXMowA=="
        },
        {
            13,
            "ownCodes",
            "BwAEAUDkKUHCSlBACfB3NiDPCBIoGTMyZeToEUYYOUYYYeTYE+SsZMAIWihBBiUIYARllAwZeaCVjPFAADSCBCYZMsmQkSk9cjNKUETJUzKieOBBQD1BDyVz"
            "StBCCSooQQolY0rQQQnqKEEI0EomAGSAB8KTCSXIoQQJeHJ4cusBARwQdgE8MrDTt08fv9zdnn58vf3w/e7kNnE+n9/9+d4+Fz9OW8sQRwYxUY+MtY52ZGoO"
            "5JHxVdF35sA4MrxOH5H2gXVkMCpcDQ9Dfw3v7+VXcZX9KMzU9uSEq24fDb77zgVX4REBV+PNhkyVm/EklV7O26t1X4FQ657xt/X9vf8uof4jEbv+rgjVP7Mj"
            "VD+SJ6l+nxOh+scXQvV35+1Vf9OZq/5iKFQ/uv+rf3+vP0sVBBBtSIItXlsS4hKShAqGJGF5okqCD4YkIbqhbgl8tkMS3ANNEtZa/yXsH7/vS5MJp/mUieYo"
            "kDLBJz43iWVoIhGdVxIJgkqJGIpIiYjKkESkOVIiauariP33x1VJ2ZhEigaMIdHo4EgkG1EZkg0EUjTKOlI21uXyspFhSNlYtaHLBt4WsLGj3/elS4m5oYtJ"
            "NUd/YsKmxMTaRBcTzoQQE+dTCTF5vJ8QE/ABgphMdQwxifoyXf1/XzdlCIy3xNhgjoYhMJz9Sl5QO4a8gO9jCUxyxC2BMaOYkpjgPFcSYxx8W2K8PU/hdwHf"
            "82OZsjMDU3RWZU+iU4Mh2VmcsFt2jPJadioSU3aGz2+LDg8XnMUZYQRnUeNtApx96tN1WSJkHP1nG+KUPzI04VgyxMFiRCj4KIwI9VxYIpTG0EWIa6ERIvBp"
            "5mN1poyCbxgU7fM/H4qbQNXk1uiQKPglJVJo3EUdMlXDmJIqcHViJlZJgGZyBb6BXAGeKSaYkqziGoRD25niA3DrAGvf5Ce5wRMx43xie4dHimz92uIhKeRa"
            "4zXnJtt7vHSu7K5FHt+dx2FC5nFJCVlwA2R7mZfTAQ=="
        },
        {
            13,
            "sharedCodes",
            "D3gyYWQETJ4RJFDyjDwjE3YAXu+APCNIYGTICCNTSo4eYYSRY4QRRo49eUZQwchgJQNGEMDImBJksCNzRlDEyIyRISMPhCcTPBnggfDsyDMyZkeG7MiAkWdk"
            "ylZyeHLrAQEcEHYBPDJoFy+fPnl+fXXx+sXV5avrC20pp9Ppwffv0bNF99NmNbE945bS94wOl7FnIkPmnrHq4kemSewZXCf3SGpI7RmPLsqGC6EfDW/f3U+L"
            "suy1MGXbNVOUdVsM0aPvUaIsvJuJsvFEQ8rKteEklh6K27N1KxNj6zbtZ+vbd/l1Mfbfp9hRf3Yx1l/pYqzfJ05i/ZYpxvpLS4z1p+P2rD/hzFh/INRZv7v+"
            "rn/77r9bOiE40HZK0MK1KaGvIUoIQ4gSpk7plGCBECV0b9IPCXi2OyWYmgxKmFX/JGw/Pj9eBk0YzA+aSIwCgybwxI+DxGwySKI7rkQSADUooiBiUETvCFHE"
            "aCqTIiLnfxHb329uL5M2asokDW8IkUYaRiLa6B0h2nCTSRrRXCZtzPXytDGsyaSN2Yc4bfh5ARtb9OZmcSpRbeJkEkPFvzFBU2SiI8XJBDOhk4nhqXQyWd9P"
            "JxPHA+RkUl0lyKT3P9PV3+/9wyUIxsaUOMC0IUEwmP2CXry7BL043scgmIERNwhGG8QExXTMc0ExisE3KcbGryn8XMB358uStFMhSTqzoyfSiUCIdiYm7KQd"
            "hbyknbApSTuF5zdJB4cTzsSMUIQzofFsApzt1Fv3liIhxehfhyFM+UVDZSpFQxgsioQ6HoUiocySIqHREDoIYS1UROR4mvFY7SmF4DMMirbz335YtBFUJLZG"
            "jaJc1xRJ+cAuqtFUREOKqhyrE21kNQBQG1053kCsAPcUEkhRVmANgqFtT+EBOOsAa7vJx4kNHokp5hM9dnigiNaPLZ5PCDnWeIm5SY893lCs7I5FHt6d9TAi"
            "M1tTRNaxAdJjmTdSBQ=="
        },
        {
            13,
            "readyCodes1",
            "ELVwZiSV0TDOioaJpDi+VsO4MWPGNPvwrU2H+PfSyhvViqv9nqeidsO4Ou95yurWj6v7nmdpwwZx9d7zKI3qxNV/31Ma1+A9D6uz7D3LsvgGcY3e81Q0qBMX"
            "P3/hsx3TKwuPvnk3Qvz8sXGwsvlrn12vYVz8/LmVBnXj4t/fe0mjuPj5gy+uXTsufv7iy5yFyuZPXlbLSbJHXxrvtLdXVxrVjqs9f3WlXu0fVh99rdOh9vz9"
            "F9eLq/3+/MvqxNWeP//ZDevH1Z4/f0U9J8meX2nYMK72/PnPjm8UV3v+/MvqO+3t+Zc5d6bMn3+pY1o8f/6K+vFL5h99i/aDOvMPocI52sXzL6GskVPbvoTF"
            "2mRfwtLajsm+hPL4enF15l+C0sAx2ZewuH6tuDrvXwL7bS+efwlKfO24uvMvobxRoxWXMEr+pgfUnX8TinPzS+bfxLLaDePqzr8J9otf8v5JlNeKqzv/JBbX"
            "dyrZJ8EOasn8izjbuYgl8y9icR3HZF/EklrxcfXmX8TShvXWXcSo/JZCUG/+bZxdL67e/NOoqOWY7NNYVrtBXL35t7G4jmOyb6Oidly9+aextFb9uHrzb6Nc"
            "l7dvY0ntWnH15t9GeZ26cfXn30bF/wvcxqj1AydD/flXUhZfK67+/DNZWjc+rv4HZ8KWss+krG7DuPrzz6SsQVz9+WeiOL/Kivlngv/PivlnUuH8gCrmn8nZ"
            "deLjGsw/k8V1av8/wZmMRgx3ggbzD0apWy+uwfsHU1o3rsH8gymvHddg/r1U1Kkf12D+vVQ4/8el8w9mSb2GcQ3mH0xZLedils6/mMUNHZN9MWV1G8U1nH8x"
            "St06/3dwMaNhc1+GhvNv5+wGcQ3nn055HWcn+3SWNnBM9u2UN6od13D+7ZQ5l7ds/u0srV0vruH82znb+f0um386LNw+nPJa9eIazT+ccucaT5twOKOpgg8a"
            "zT+hsoZ14hq9f0Pljsm+obNrx8c1mn9Dy5xt7RNa7PwUzp5/QssaNoprNP+EltRyTKkTWlI/rtH8I6pwfs3sZzXuKnMu+DQMVzSa/xsTIb7W/INa2rCus5R9"
            "URXx2mWfVEXdBo7LvqmlDWo5LvuqKurXc1z2WS1xDrCs1vy7qnD+gWW15h8WczCXfVlLazuXVTb/stgP4LQOhzXa5PfqQXz8/BMra+gMWTb/xNgpstXL3r+x"
            "cudCyubf2LI69R2XfWNL4us4LvvG2H8Hw+wjU2prl31ki+N1XfvIljSMjwM="
        },
        {
            13,
            "readyCodes2",
            "IA3MkJMqj7NsJi6ZnDU2LPbu3r17+d+9iQo1/k5t2JIG77zfcRLmLfbO/x0ndsEi74LfcYYvPs278HecuCXzvYve5cR4T/sdB+yM+B1lRONp3iW/4yScNt/b"
            "+E7C14D0UcKOF/41anwnbAws9p20r1m42Nv4Ttxxpy3wNr6bd/wSb+M7gQ+dN8/b+E7iI5BQ7DuRxzZAyR368Ea4d6cet2Sed947qcctnPcfU3e8wkM07538"
            "hy70zns3/hHzvfPeif+axYu8896JP2EhlNzxxy1e7J33TvzXNC7xznsn/hGL4N4d/wjMWdw78Q8Haeg78Scsavw/x+940dfS/HcGIQFDO/SdSYhdAtvuSRgq"
            "SO5JGD4PJPckDGtc6J3/ziTEnQaSexKGLmrwzn93EmBtD31nEuIa53kXvDMJw5Ys+W+T4Gh+s44WvDMTcZj5+HdmYgROgfh3ZgJWfPy7IzGswbvgnZEYugiW"
            "3CMBAxX/zkRcg4mIf2cihs4HyT0R8Q2N3oXvTMTwxQv/vxPhgG+upoXvzMY1C70L3xmNhAaQ3KMxYh5OIvdsDJ0Pkns2EuZ5F74zGsMbFnkXvjMbw4R592zE"
            "z2vwLnxnNobNX+Bd9M5sJPzbArPhoH77k7TonSmJbWzwLnpnTIYvaPQuem9MICn3mMQuWOxd9M6YwE2Y8M6YxGFVJrwzJrg/E94ZkwQsoIR3xuSa+Y3e094Z"
            "k6Hz/y/X1X+9DR102jsDE7dgofe0dwcmZoH3tHcGBm6/4e/MS8L8Rd7T3pmXBOzH4e8MTDxO3OHvDExsAyZm+DsTMxT33PB3JiYWh++IdyYmbsF/f4V7Cnih"
            "v6DF78zONad5F78zOsPmIyf36Aw/DST37AzDhT3indmJxeSNeGd2hs9b6F38zuxcg/U74p3RAXH34AzDjXDNO4MzDNPoMWFwHKpKHy15Z4Ricfpf8+4MwZV/"
            "zTszdM28Ru+Sd2YIDotr3hmhoVgK17wzQiMWL/EueWeE4htA6hoh+C10zTtDlIDVDMuqkxWLCfbAMEUO/bv2U2PDOwM1fDH+GsW8M1EJjYLlHqmEBfgXFfPO"
            "TA0/rQEs91Ql4NdJbMM7YxWPAYxteGeuErAD4RdgJwsYwHJP1nD8BoGjrZMFC8Cjw2A5nDyzEH/w3CMWi/sk9t1/eDCKkHrXX7yEhZiQrt94I3A3xb77Hy++"
            "Eb/sun7kwd5BMfeQxc0TLPeQDcUfoNh3f+bFL270Ag=="
        },
        {
            13,
            "readyCodes3",
            "MAlNS/PzCo0jmpYXj8guMzZtl9Cx7pQpU3b+8qssINqtVbu0U0Ld9ms509t3rNthLWfKdjvU3W4t57KOO9bdfi2noFOHujt8zsmvu+NaDtmZsZYyo92OdTut"
            "5UzfsUPddp8lPBNJP07Y+cbdT7T7LGwENuWztGdu37Fuu8/iLthxu7rtPs97Wqe67T4LfGr79nXbfZb4DExoymeRT0lApXjol7VD9/HUCzq1r9v+s9QLtm//"
            "e+rOt7ySaP9Z/lO3r9v+8/hndKjb/rP4Z3bcoW77z+Kfvj0qxeMv6NixbvvP4p/ZrlPd9p/FP2MHdB+PfwbOWcFn8V+GpKmfxT99h3au+J1v8olEh88GYToO"
            "7dTPJmFKJ7Qdn4SpLCk+CZe1R1J8Ei5tt33dDp9NQsGOSIpPwtQdEup2+HwSaG1P/WwSCtq1r7vdZ5NwaadO4iQ4zd8OJrb7bCYKcOanfTYTM/AUmPbZTNCK"
            "n/b5SFyaUHe7z0Zi6g5oKT4SNFDTPpuImTgR0z6biKkdkBSfiGkJ7epu/9lEXNZx+/UT4cC3NiC2/2w2Zm5fd/vPRmN6ApLiozGjPZ5E8dmY2gFJ8dmY3r7u"
            "9p+NxmUJO9Td/rPZuJQ1H5+Nae0T6m7/2Wxc2mG7ujt8NhvT/1tgNhzqb11C7PDZlExpl1B3h8/G5LLt2tXd4YsxoaTiYzJlu451d/hsTOgmnP7ZmBTgqpz+"
            "2Zhgf07/bEym4wKa/tmYzOzQru6On43J1A7CdfWv366+xI6fDUzBdtvX3fHzgcnfru6Onw0M3X6XfTYv0zvsUHfHz+ZlOu7Hyz4bmGl44l722cBMScCJueyz"
            "iZmK99xln03MFDx8Z3w2MQXb/XGFDxbw5b5HdPxsdmbuWLfjZ6NzaQfMKT46l+2IpPjsXIoX9ozPZmcKTt6Mz2bnsvbb1+342ezMxPU747PRIfH44FyKN8LM"
            "zwbnUpzGQRMGx1F1xxOdPhuhKXj6z/x8hujKn/nZDM1s365up89miA6LmZ+N0FRcCjM/G6EZHTvV7fTZCE1LQFJihOhZaOZnQzQdVzMtqz7WFJzgQRimyNH/"
            "xQqiXcJnA3VZR3w1yv9soqa3Y1nxkZq+Hb5F5X82U5ftmICs+FRNx6eTKQmfjdU0HMApCZ/N1XTcgfQE2MciBrHik3UZPoPQ0dbHogUwqMNgOU6+uT2+4MVH"
            "bAreJ1M+f8OjUaTUE69407fHCUk8483Au2nK5+9409rhk13iIY/2DsTiQ1bQnmXFh2wqvgBN+fwxb1rHdnUB"
        },
        {
            13,
            "readyCodes4",
            "QKVGItwZNduN3p72UNI0ykoXj9y9e/fRf6clEcreSZuypHRk+TueqeWLR857x1M5f+HI+e94pi1eNHLBO57wknkjF/7FUzFy0TserFP1jqWqbNHIJe94pi6a"
            "N7Lszxs+U5n+acOOSr5P2Z+XTRdW+edtn7lg8ciyP687vGj+yLK/7HvykpFlf174pPLykWV/3niV2lDln1deWaqSUkufVqbap7YeXlI+svzPWw8vKP+/bN1R"
            "az/lf97/pAUjy/+y/qp5I8v/vP4zFy8cWf7n9U9doJJS6w8vXjyy/M/rP7NsycjyP6+/aqFqn1p/lbqz8J/XP02ZJv15/VMXlv0f63c08VPM+/MhTFVHO+nP"
            "l1C5RNVOXcIk25S6hGnlypS6hCllC0bO+/MlhBcpU+oSJi0sHTnvL5eAv+1Jf76EcFn5yPl/voQpS5b8vy/BGb6zlvl/vomwuvnJf76JqvLFI+f/+SbwFz/5"
            "LycxpXTk/D+fxKSFqlLqJPCgJv/5Is5UFzH5zxcxaZ4ypS5icmnZyAV/vohpixf8/38RDu4pYMGfb+PMBSMX/Pk0ppYqU+o0qsoXjVzw59uYNE+ZUrcxtXzk"
            "gj+fxrTShSMX/Pk2ptjlU7cxubx05II/38aUefNHLvzzbUx9f4HbcKzv+zwL/3wllWWlIxf++UymzS8bufBvzwQ3lTqTyvmLRy7885lULhq58M9nEla/yql/"
            "PhP6/5z65zOZqn5AU/98JmfOKxu56M9nMmle+fsTnIkT8c5aFv35YMLzF4xc9JeDqZg/ctGfD2ZK+chFf76XqfMWjlz053uZqv6P0/58MJMXLB656M8HU1mq"
            "Lmbany9m0mJlSl1M5fwlIxf/+WLC8+e938HFOGHFL7H4z7dz5qKRi/98OlPmqT2lTmfaImVK3c6UJeUjF//5dirV5VX9+XamlS8YufjPt3Om+v1W/fl0MDx1"
            "OFNKF4xc8ufDmaKu0TXhcJxUTzFL/nxClYvnjVzylxuaokypGzqzvGzkkj/fUJXabeqEJqmfwpl/PqGqxUtGLvnzCU0uVabBE5q8cOSSPx/RVPVrxp/VCVel"
            "umAXhity8q/uo6z0zwc1bfF8tanURU0ts12pk5o6f5FypW5q2qJS5Upd1dSFC5QrdVaT1QFWlv75rqaqf2Bl6Z8PCx3oSl3WtHJ1WZV/viz8Abg6HJbT5K8W"
            "UFb25xOrXKwWWfnnE8NTxK1X/uXGpqgLqfzzjVXNW6hcqRubXDZPuVI3hv8dGpY6snC57Uod2aQyu27qyCYvLhsJ"
        },
        {
            13,
            "readyCodes5",
            "UCkg7M8M+byAY71u7AOpKWrhqFGjmq15HgQFqStom5oUoXJFZkupFqpWZCoNGgkbrMhsqxsLG67IVDUqYaNVmTVh4xUZ1NlZEdlJbSzUrMhsNVYJU1c2fJeE"
            "Pm549qj3ClJXlk2FVVa2fbehWpi6su5q4wbC1FV9b2iEqSsLX1cqhakrG98hDVVWVl5JIaSb0rdTif1N61WNUqhc2Xq1oXJ367PHWihQrux/vaFQuar+HZVQ"
            "ubL+u+pGQuXK+rcaEtJN/VW1WqhcWf/dVI1QubL+nUbE/qb+HbKz6sr6t0lofWX9W41Sv6t/9pRPFqhWDmGLjHZ95RIqGqJ9s4R1PnSzhG0lCd0sYTO1oVC1"
            "cgnVxiR0s4T1RilC1aol4Gd7feUSqqlKYYOVS9jUaP5Ywuzl/7KToMHKTVTJ5jdWbmJHqRY2WLkJ/MRvrJrEZoqwwcpJrDciSjeTwEFtrFzEXbKIjZWLWFeR"
            "0M0iNlJShQ1XLmJb3TBvEbPzRTlBw5XbuNtQ2HDlNLZSSOhmGjvKxsKGK7exriKhm21sKYUNV05jO6WRsOHKbWzy8jfb2FCmCBuu3MamqoGw0cptbO1bYBuz"
            "6D97saDRypVUUlOEjVbOZLtBqrDR6plgUzczqTRQCxutnEmlsbDRyplUyadya+VM6Pu5tXImW+QDtLVyJndVqcLGK2eyrlLum2AmM8SftggarxxMtUFDYeNV"
            "g1lrIGy8cjCbSmHjlXvZUjUSNl65ly3yfdxeOZiNhmph45WDqaSQxWyvXMy6moRuFlNpoBGqVy6m2kC1r4PFzGBfelegXrmdu42F6pXT2VSRnm6ms92YhG62"
            "s6lRCtUrt1Mhy9tZuZ1tZUOheuV27pLP787K6SD8ZjibKQ2FmpXD2SRrfGnCcGbUzycLNCsnVFGrhJpVG9okoZsN3VWmCjUrN7RDur2Z0Dr5KNxdOaEdtUao"
            "WTmhjRQSejKhjUZCzcoRbZFPM36srlMVsuCXMKxoxv+PTRGkpqwc1La6AWnqZlFbqXzqZlJbDRqT1M2mthunkNTNqrYaNSSpm1ltkAFWUlbuaot8AyspK4eF"
            "CUzdLGtbSZZVWbks/AC81GFYM5P/ekNBaurKiVXUpMjKyonhFLH1yqqNbZKFVFZubEfViKRuNraRqiKpm43hd4dgNyOrKvnUzcjWU3ndm5FtqFOF"
        },
    };
};

} // namespace updraft::test
