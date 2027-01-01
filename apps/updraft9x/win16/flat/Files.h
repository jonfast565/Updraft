// +--------------------------------------------------------------------------------------------------+
// | File:        Files.h                                                                             |
// | Description: The class Files                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Object.h"
#include "Registers.h"

#include <windows.h>

// Files and folders through DOS, and what the Win32 calls name with a handle.
namespace updraft::win16
{

class Files
{
public:
    static HANDLE add(Object::Kind kind, int number);
    static Object* of(HANDLE handle, Object::Kind kind);
    static void remove(HANDLE handle);

    static int open(const char* path, int how, bool make); // -1: no
    static int read(int file, void* to, unsigned count);
    static int write(int file, const void* from, unsigned count);
    static long seek(int file, long to, int from);
    static bool close(int file);
    static bool commit(int file);
    static DWORD error(const Registers& r);
    static void filled(WIN32_FIND_DATAA* to, const unsigned char* dta);
    static void everything(const char* pattern, char (&to)[MAX_PATH]);
    static bool search(const char* pattern, unsigned char* dta, bool next);
    static FILETIME time(unsigned date, unsigned time);                        // DOS keeps them in local time
    static bool split(const FILETIME& moment, unsigned* date, unsigned* time); // false: DOS has no such day
    static bool stamp(int file, unsigned date, unsigned time);

private:
    static constexpr long long kMinute = 600000000; // in FILETIME's tenths of a microsecond

    static long bias(); // minutes behind Greenwich
};

void setError(DWORD error);

} // namespace updraft::win16
