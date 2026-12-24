#pragma once
#include <Files.h>

namespace updraft::macos9 {

// What the Mac this runs on has: System 6 to Mac OS 9, some of them without colors.
class MacSystem {
public:
    static constexpr short kSystemDisk = -32768;

    static long version();                       // 0x0922
    static bool before7() { return version() < 0x0700; }
    static bool color();                         // Color QuickDraw
    static bool has(OSType gestalt);
    static bool codeCache();                     // a 68020 or better: the call to empty the cache is only there with one
    // One of the system's folders. Before Mac OS 8 there is no Applications folder: it is made at the top of the disk. System 6
    // keeps all else in its System Folder, and has no Trash that a program can use: "Replaced Applications" is its stand-in.
    static bool folder(OSType type, short *volume, long *id, short disk = kSystemDisk);

private:
    static bool systemFolder(short *volume, long *id);
    static bool atTop(const char *name, short *volume, long *id, short disk);
};

// The File System's calls on an FSSpec, made of older ones that System 6 has too.
class Hfs {
public:
    static OSErr spec(short volume, long folder, const unsigned char *path, FSSpec *out);   // fnfErr when only the last name is missing
    static OSErr open(const FSSpec &file, bool resources, bool write, short *ref);
    static OSErr create(const FSSpec &file, OSType creator, OSType type);
    static OSErr remove(const FSSpec &item);
    static OSErr rename(const FSSpec &item, const unsigned char *name);
    static OSErr move(const FSSpec &item, long folder);                  // on the same disk
    static OSErr makeFolder(const FSSpec &where, long *id);
    static OSErr unlock(const FSSpec &file);
    static OSErr about(const FSSpec &file, FInfo *info);
    static OSErr set(const FSSpec &file, const FInfo &info);

private:
    static HParamBlockRec block(const FSSpec &item);
    static OSErr old(short volume, long folder, const unsigned char *path, FSSpec *out);
};

} // namespace updraft::macos9
