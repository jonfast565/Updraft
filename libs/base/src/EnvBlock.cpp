#include "EnvBlock.h"

#include "updraft/base/Environment.h"

#include <cstdlib>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <FindDirectory.h>
#include <image.h>
#endif
#endif

namespace updraft::base
{

EnvBlock::EnvBlock(const Environment* env)
{
    if (!env)
    {
        return;
    }

    m_entries = env->entries();

    for (std::string& e : m_entries)
    {
        m_ptrs.push_back(e.data());
    }

    m_ptrs.push_back(nullptr);
}

} // namespace updraft::base
