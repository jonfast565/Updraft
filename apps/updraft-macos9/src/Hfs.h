// +--------------------------------------------------------------------------------------------------+
// | File:        Hfs.h                                                                               |
// | Description: The File System's calls on an FSSpec, made of older ones that System 6 has too.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Files.h>

#include <string>

namespace updraft::macos9
{

// The File System's calls on an FSSpec, made of older ones that System 6 has too.
class Hfs
{
public:
    static OSErr spec(short volume, long folder, const unsigned char* path,
                      FSSpec* out); // fnfErr when only the last name is missing
    static OSErr open(const FSSpec& file, bool resources, bool write, short* ref);
    static OSErr create(const FSSpec& file, OSType creator, OSType type);
    static OSErr remove(const FSSpec& item);
    static OSErr rename(const FSSpec& item, const unsigned char* name);
    static OSErr move(const FSSpec& item, long folder); // on the same disk
    static OSErr makeFolder(const FSSpec& where, long* id);
    static OSErr unlock(const FSSpec& file);
    static OSErr about(const FSSpec& file, FInfo* info);
    static OSErr set(const FSSpec& file, const FInfo& info);

private:
    static HParamBlockRec block(const FSSpec& item);
    static OSErr disk(const std::string& name, FSSpec* out);
    static OSErr enter(short volume, long folder, const std::string& path, FSSpec* in);
    static OSErr old(short volume, long folder, const unsigned char* path, FSSpec* out);
};

} // namespace updraft::macos9
