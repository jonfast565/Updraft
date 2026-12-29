// Files and folders through DOS, and what the Win32 calls name with a handle.
#pragma once
#include "Near.h"

#include <windows.h>

namespace updraft::win16
{

struct Object
{
    enum Kind { Free, File, Find, Program, Event };

    Kind kind;
    int number;      // a file's, or a program's task
    int code;        // how a program ended
    char path[MAX_PATH];
    unsigned char search[44];
    bool first;
};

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
    static bool search(const char* pattern, unsigned char* dta, bool next);
    static FILETIME time(unsigned date, unsigned time);
};

void setError(DWORD error);

} // namespace updraft::win16
