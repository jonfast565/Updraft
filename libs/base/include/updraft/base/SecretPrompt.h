// +--------------------------------------------------------------------------------------------------+
// | File:        SecretPrompt.h                                                                      |
// | Description: Reads a password for a command-line tool: from the terminal without showing it, or  |
// |              one line from standard input when that is a pipe or a file.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <optional>
#include <string>

namespace updraft::base
{

// Reads a password for a command-line tool: from the terminal without showing it, or one line from standard input when
// that is a pipe or a file. Never from an argument, where `ps` and the shell's history would keep it.
class UPDRAFT_BASE_EXPORT SecretPrompt
{
public:
    static bool interactive(); // standard input is a terminal
    static std::optional<std::string> read(const std::string& prompt, std::string* why);
    // Typed twice on a terminal, read once from a pipe.
    static std::optional<std::string> readNew(const std::string& prompt, std::string* why);
    // The one line in a file ("-" = standard input), such as a token somebody saved: at most 4 KB, without the spaces
    // around it.
    static std::optional<std::string> fromFile(const std::string& path, std::string* why);

private:
    static constexpr std::size_t kMaxFileBytes = 4096;

    static std::optional<std::string> line(std::string* why);
    static bool readContent(const std::string& path, std::string* text, std::string* why);
};

} // namespace updraft::base
