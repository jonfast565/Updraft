#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#include <string>
#include <vector>

namespace updraft::ide_ui {

// Makes packages of a script that is open: one to install, or one that only shows the wizard.
class UPDRAFT_IDE_UI_EXPORT ScriptBuild {
public:
    struct Script {
        std::string name, text;   // what messages call it, and its text
        std::string folder;       // where !include looks; "" = nowhere
        std::string payload;      // the folder with the files to install; "" = not chosen
    };
    struct Made {
        std::string error;                          // "" when it worked
        std::vector<uds::Diagnostic> diagnostics;
        bool ok() const { return error.empty(); }
    };

    struct Checked {
        std::string error;                          // "" when it could be checked
        std::vector<uds::RequirementStatus> results;
    };

    static std::vector<uds::Diagnostic> check(const Script &s);   // on every system, without looking at the payload
    static Made package(const Script &s, const std::string &platform, const std::string &file);
    // For this computer, without the files, the requirements and the activation: enough to walk through the wizard. Only the
    // licence text and the wizard's pictures are taken from the payload.
    static Made preview(const Script &s, const std::string &file);
    static Checked checkHere(const Script &s);      // this computer against the requirements; installs nothing

private:
    static uds::CompileOptions options(const Script &s, const std::string &platform);
    static Made write(const uds::Program &p, const std::string &payload, const std::string &file);
    static void copyShown(const uds::Program &p, const std::string &from, const std::string &to);
};

} // namespace updraft::ide_ui
