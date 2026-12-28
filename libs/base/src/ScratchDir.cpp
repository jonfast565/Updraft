#include "updraft/base/ScratchDir.h"

#include "updraft/base/Fs.h"
#ifdef _WIN32
#include "updraft/base/TrustedPath.h"
#endif

#include <cctype>
#include <filesystem>
#include <random>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace updraft::base
{

ScratchDir::ScratchDir()
{
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec);

    if (ec)
    {
        return;
    }

    std::random_device rd;
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const fs::path dir = base / ("updraft-" + std::to_string(rd()) + "-" + std::to_string(rd()));

        if (!fs::create_directory(dir, ec) || ec)
        {
            continue; // false: someone else's; try another name
        }

#ifdef _WIN32
        TrustedPath::restrictToOwner(Fs::utf8(dir), nullptr);
#else
        fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
#endif
        m_path = Fs::utf8(dir);
        return;
    }
}

ScratchDir::~ScratchDir()
{
    if (m_path.empty())
    {
        return;
    }

    std::error_code ec;

    fs::remove_all(Fs::path(m_path), ec);
}

} // namespace updraft::base
