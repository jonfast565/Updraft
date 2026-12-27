#include "Loops.h"

#include "Loop.h"
#include "StdLoop.h"

#include <doctest/doctest.h>

#include <cmath>
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <process.h>
#endif

std::vector<std::string> Loops::names()
{
    return { "eventloop" };
}

std::unique_ptr<Loop> Loops::make(const std::string&)
{
    return std::make_unique<StdLoop>();
}
