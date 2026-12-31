// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesPush.h                                                                      |
// | Description: packages: what the system's package manager installs, removes, updates or holds.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/rule_lang/Packages.h"

// packages: what the system's package manager installs, removes, updates or holds.
class PackagesPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

private:
    updraft::fleet::Packages m_packages;
};
