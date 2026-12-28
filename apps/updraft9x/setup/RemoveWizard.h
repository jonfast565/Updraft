// +--------------------------------------------------------------------------------------------------+
// | File:        RemoveWizard.h                                                                      |
// | Description: The pages of legacy::Removal in the window.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SetupHost.h"
#include "SetupSystem.h"
#include "updraft/legacy/Removal.h"
#include "WizardWindow.h"

#include <string>

namespace updraft::win9x
{

// The pages of legacy::Removal in the window.
class RemoveWizard : public WizardWindow
{
public:
    RemoveWizard(HINSTANCE program, const std::string& folder);

protected:
    void show() override;
    void goOn() override;
    bool mayClose() const override;
    void changed(int control, int what) override;

private:
    SetupHost m_host;
    SetupSystem m_system;
    legacy::Removal m_removal;
};

} // namespace updraft::win9x
