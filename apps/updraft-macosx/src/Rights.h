// +--------------------------------------------------------------------------------------------------+
// | File:        Rights.h                                                                            |
// | Description: On old Mac OS X, a file's mode, owner and group, written as text and read back.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

namespace updraft::macosx
{

struct Rights
{
    unsigned mode = 0644;
    int owner = 0;
    int group = 0;

    static Rights of(const std::string& s)
    {
        Rights rights;
        Rights read;

        return std::sscanf(s.c_str(), "%o %d %d", &read.mode, &read.owner, &read.group) == 3 ? read : rights;
    }

    std::string text() const
    {
        char out[64];

        std::snprintf(out, sizeof out, "%o %d %d", mode, owner, group);
        return out;
    }
};

} // namespace updraft::macosx
