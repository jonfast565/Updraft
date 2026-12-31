// +--------------------------------------------------------------------------------------------------+
// | File:        IncomingFile.h                                                                      |
// | Description: A file of a release that arrives in pieces, and is checked while it does.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Sha256.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

// A file of a release that arrives in pieces, and is checked while it does.
struct IncomingFile
{
    static constexpr std::int64_t kCheckAtOnce = 64 * 1024 * 1024;

    std::int64_t size = 0;
    std::int64_t have = 0;
    std::int64_t checked = 0;
    std::unique_ptr<updraft::base::Sha256> hash = std::make_unique<updraft::base::Sha256>();
    bool ready = false;

    void startOver()
    {
        *this = IncomingFile
        {
            size
        };
    }

    std::string append(const std::string& path, std::string_view bytes); // "" or why not
    void check(const std::string& path);                                 // goes on with it, for a while
};
