#pragma once
#include <optional>
#include <string>
#include <vector>

namespace updraft::win9x {

// COMMAND.COM does not hand a script's exit code to the program that started it, and has no %ERRORLEVEL%. So the script is
// called from a wrapper that finds the code with "if errorlevel" and writes it to a file. No file, or anything but a
// number in it, means that the script never got to its end.
class BatchWrapper {
public:
    static constexpr std::size_t kMaxLine = 120;   // COMMAND.COM cuts a line off at 127

    // "" = the arguments mean the same to COMMAND.COM and cmd.exe as they do in the manifest, else why not.
    static std::string refusal(const std::vector<std::string> &args);
    // `script` and `result` are short (8.3) paths. "" when the call would not fit on one line.
    static std::string text(const std::string &script, const std::vector<std::string> &args, const std::string &result);
    static std::optional<int> exitCode(const std::string &resultFile);
};

} // namespace updraft::win9x
