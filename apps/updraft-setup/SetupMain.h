// +--------------------------------------------------------------------------------------------------+
// | File:        SetupMain.h                                                                         |
// | Description: One run of the installer: reads the command line, loads the package, asks for       |
// |              elevation, and installs or removes, silently or with the wizard.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ConsoleProgress.h"
#include "updraft/setup/SetupSession.h"
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include "updraft/quick_style/Graphics.h"
#include "updraft/setup_ui/Preparing.h"
#endif

#include <memory>
#include <optional>
#include <string>
#include <vector>
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include <QCoreApplication>
#endif

// One run of the installer: reads the command line, loads the package, asks for elevation, and installs or removes,
// silently or with the wizard. UPDRAFT_SETUP_CLI_ONLY builds the self-contained stub (no Qt, no wizard): silent only.
class SetupMain
{
public:
    SetupMain(int argc, char** argv);
    int run();

private:
    std::optional<int> answered() const;
    void start();
    int fail(const std::string& why, int code) const;

    bool isModifying() const { return !m_options.modifyDir.empty(); }

    bool isRepairing() const { return !m_options.repairDir.empty(); }

    void showPreparing();
    std::optional<int> load();
    std::optional<int> loadInstalled();
    std::optional<int> loadForMaintenance();
    std::optional<int> loadPackage();
    std::optional<int> elevated();
    int runSilently();
    void sayResult(const updraft::uds::RunResult& result) const;
    int codeOf(const updraft::uds::RunResult& result) const;
#ifdef UPDRAFT_SETUP_CLI_ONLY
    static int refuseWizard();
#else
    int runWizard();
#endif

    [[maybe_unused]] int m_argc; // only the wizard needs them
    [[maybe_unused]] char** m_argv;
    std::vector<std::string> m_args;
    updraft::setup::SetupOptions m_options;
#ifndef UPDRAFT_SETUP_CLI_ONLY
    std::unique_ptr<updraft::quick_style::Graphics> m_graphics; // goes last: it may start setup again
    std::unique_ptr<QCoreApplication> m_app;
#endif
    std::unique_ptr<updraft::setup::SetupSession> m_session;
    // Preparing a large package (copy, hash, unpack) takes a while before anything else can be shown.
    std::unique_ptr<updraft::base::ConsoleProgress> m_loading;
#ifndef UPDRAFT_SETUP_CLI_ONLY
    std::unique_ptr<updraft::setup_ui::Preparing> m_preparing;
#endif
};
