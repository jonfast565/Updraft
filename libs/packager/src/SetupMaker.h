// +--------------------------------------------------------------------------------------------------+
// | File:        SetupMaker.h                                                                        |
// | Description: Setup programs that are not called one.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/packager/Program.h"

namespace updraft::packager
{

// Setup programs that are not called one. What wraps the product says its own name and version, not the product's.
struct SetupMaker
{
    static std::string nameOf(const std::string& path) { return base::Fs::utf8(base::Fs::path(path).filename()); }

    static bool soundsLikeSetup(const std::string& file)
    {
        const std::string lower = base::Text::lower(nameOf(file));

        return base::Text::contains(lower, "setup") || base::Text::contains(lower, "install");
    }

    const char* what;
    std::vector<std::string> quiet;
    bool namesItself = false;

    static std::optional<SetupMaker> of(const std::string& path, const Program& p);
};

} // namespace updraft::packager
