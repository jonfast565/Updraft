// +--------------------------------------------------------------------------------------------------+
// | File:        BundleCommand.h                                                                     |
// | Description: updraftctl fleet files: what a machine sent back for `push --action collect`,       |
// |              sealed to whoever signed it.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <functional>
#include <optional>
#include <string>

// updraftctl fleet files: what a machine sent back for `push --action collect`, sealed to whoever signed it.
class BundleCommand
{
public:
    using Call = std::function<std::optional<updraft::base::Json>(const std::string& path,
                                                                  std::string* error)>; // a GET of the admin API

    static int save(const updraft::base::CommandLine& p, const Call& call);

private:
    static std::string filePieces(const updraft::base::Json& page);
    // The output's "file" pieces, joined.
    static std::optional<std::string> pieces(const std::string& command, const std::string& machine, const Call& call,
                                             std::string* why);
};
