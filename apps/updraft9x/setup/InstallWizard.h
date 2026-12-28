// +--------------------------------------------------------------------------------------------------+
// | File:        InstallWizard.h                                                                     |
// | Description: The pages of legacy::Installation in the window.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SetupHost.h"
#include "SetupSystem.h"
#include "updraft/legacy/Installation.h"
#include "WizardWindow.h"

#include <string>

namespace updraft::win9x
{

// The pages of legacy::Installation in the window.
class InstallWizard : public WizardWindow
{
public:
    InstallWizard(HINSTANCE program, const std::string& file);

protected:
    void show() override;
    void goOn() override;
    void goBack() override;
    bool mayClose() const override;
    void changed(int control, int what) override;

private:
    void showOptions() const;
    void showButtons() const;
    void install();
    void browseFolder();
    void browseFleet();

    SetupHost m_host;
    SetupSystem m_system;
    legacy::Installation m_installation;
};

} // namespace updraft::win9x
