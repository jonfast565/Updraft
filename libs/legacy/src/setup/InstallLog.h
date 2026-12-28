// +--------------------------------------------------------------------------------------------------+
// | File:        InstallLog.h                                                                        |
// | Description: What a product left on this computer, in a file of its own.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ground.h"
#include "Installed.h"
#include "updraft/base/Crypto.h"
#include "updraft/legacy/Setup.h"

#include <set>

namespace updraft::legacy
{

// What a product left on this computer, in a file of its own.
class InstallLog
{
public:
    static std::string path(const std::string& folder, const std::string& product)
    {
        return folder + "/inst/" + base::Crypto::sha256Hex(product).substr(0, 8) + ".jsn";
    }

    static std::string script(const std::string& folder, const std::string& product)
    {
        return folder + "/inst/" + base::Crypto::sha256Hex(product).substr(0, 8) + ".uds";
    }

    static std::set<Installed> read(const Ground& ground, const std::string& path, std::string* into = nullptr);

    static std::vector<std::string> sections(const Ground& ground, const std::string& path);

    static std::string text(const Setup::Order& order, const std::string& into, const std::set<Installed>& items);
};

} // namespace updraft::legacy
