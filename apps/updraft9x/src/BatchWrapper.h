// +--------------------------------------------------------------------------------------------------+
// | File:        BatchWrapper.h                                                                      |
// | Description: COMMAND.COM does not hand a script's exit code to the program that started it, and  |
// |              has no %ERRORLEVEL%.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace updraft::win9x
{

// COMMAND.COM does not hand a script's exit code to the program that started it, and has no %ERRORLEVEL%. So the script
// is called from a wrapper that finds the code with "if errorlevel" and writes it to a file. No file, or anything but a
// number in it, means that the script never got to its end.
class BatchWrapper
{
public:
    static constexpr std::size_t kMaxLine = 120; // COMMAND.COM cuts a line off at 127

    // "" = the arguments mean the same to COMMAND.COM and cmd.exe as they do in the manifest, else why not.
    static std::string refusal(const std::vector<std::string>& args);
    // `script` and `result` are short (8.3) paths. "" when the call would not fit on one line.
    static std::string text(const std::string& script, const std::vector<std::string>& args, const std::string& result);
    // Runs `wrapper` with what it prints in `output`. COMMAND.COM redirects a program it starts, not a batch file it
    // calls, so this starts another COMMAND.COM. Error messages of DOS programs are not caught. All short paths; ""
    // when it would not fit.
    static std::string printingTo(const std::string& commandCom, const std::string& wrapper, const std::string& output);
    static std::optional<int> exitCode(const std::string& resultFile);
};

} // namespace updraft::win9x
