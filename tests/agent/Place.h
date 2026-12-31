// +--------------------------------------------------------------------------------------------------+
// | File:        Place.h                                                                             |
// | Description: On a Mac, a temporary place with made applications to install vendors' disk images  |
// |              into.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fixture.h"
#include "support/MacMaker.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Fs.h"

#include <string>
#include <vector>
#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#endif

struct Place
{
    using Maker = updraft::test::MacMaker;

    ::updraft::test::TempDir dir;
    std::string root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
    Maker make{ root };
    std::vector<std::string> lines;

    ExternalInstaller::Host host();

    ExternalResult install(const std::string& image, const std::string& team = {});

    std::string version(const std::string& app = "Demo") const
    {
        return readAll(root + "/Applications/" + app + ".app/Contents/Resources/version");
    }

    bool nothingLeft() const
    {
        return !updraft::base::Fs::existsAny(root + "/area/image") && !updraft::base::Fs::existsAny(root + "/area/new");
    }
};
