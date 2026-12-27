// +--------------------------------------------------------------------------------------------------+
// | File:        Interpreter.h                                                                       |
// | Description: Runs a compiled script: install, uninstall, modify, prerequisite checks and custom  |
// |              page validation.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/RequirementStatus.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/SystemContext.h"
#include "updraft/uds_runtime/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

class OpRegistry;

namespace internal
{

struct FlowChain;
class Session;

}

class UPDRAFT_UDS_RUNTIME_EXPORT Interpreter
{
public:
    // Every `Requires` of the script against this machine; installs nothing. A run checks them again itself.
    static std::vector<RequirementStatus> checkRequirements(const Program& program, const RunOptions& options,
                                                            std::string* err = nullptr);
    // Install / upgrade / downgrade / repair: .onInit -> mode callback -> selected sections -> .onInstSuccess.
    static RunResult run(const Program& program, const RunOptions& options);
    // Uninstall: un.onInit -> un.onUninstall -> remove everything in `log` (reverse order) -> un.onUninstSuccess.
    static RunResult uninstall(const Program& program, const InstallLog& log, const RunOptions& options);

    // Modify (change which sections are installed), in one journaled run, so a failure puts everything back:
    // .onInit -> for each section in `remove` (last first): function `un.<id>` if the script has one, then the log
    // entries that section installed, in reverse -> each section in `add` -> .onModifySuccess.
    // The result's installLog is the new complete log (what is left of `log` plus what was added).
    static RunResult modify(const Program& program, const InstallLog& log, const std::vector<std::string>& remove,
                            const std::vector<std::string>& add, const RunOptions& options);

    // Runs a custom page's validate function against options.presetVars. It may only read (the compiler enforces it).
    // Returns an empty string when the page is accepted, else the text it passed to Abort (or the script error).
    static std::string checkPage(const Program& program, const RunOptions& options, const std::string& function);

    // Expands script text ($INSTDIR/data, ${NAME}) the way a run with these options would, for showing it; nothing
    // runs. Returns `text` unchanged (and sets *err) if it cannot be expanded.
    static std::string expandText(const Program& program, const RunOptions& options, const std::string& text,
                                  std::string* err = nullptr);

    // The directory a run would install into (options.instDir or the script's InstallDir, expanded); empty + *err on
    // failure.
    static std::string defaultInstallDir(const Program& program, const RunOptions& options, std::string* err);

    // Ops declared in the compile-time table without a runtime implementation (must be empty).
    static std::vector<std::string> missingImplementations(const OpRegistry* ops = nullptr);

private:
    static std::string hostOsName();

    static RunOptions readOnly(const RunOptions& options);

    // Takes a section off the machine and out of `kept`, the log of what stays; *count goes on counting its entries.
    static void removeSection(internal::Session& session, const SectionIR& section, InstallLog* kept, int* count,
                              internal::FlowChain* chain);
};

} // namespace updraft::uds
