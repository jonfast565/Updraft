// +--------------------------------------------------------------------------------------------------+
// | File:        QtLoop.h                                                                            |
// | Description: Runs the local IPC server tests on the Qt event loop.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../ipc/Loop.h"
#include "updraft/io/QtReactor.h"

#include <cstring>
#include <QtCore>

namespace updraft::test::ipc_cases
{

class QtLoop final : public Loop
{
public:
    io::Reactor& reactor() override { return m_reactor; }

    void runUntil(const std::function<bool()>& done, int ms) override;

private:
    io::QtReactor m_reactor;
};

} // namespace updraft::test::ipc_cases
