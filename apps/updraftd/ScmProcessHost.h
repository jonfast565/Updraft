// +--------------------------------------------------------------------------------------------------+
// | File:        ScmProcessHost.h                                                                    |
// | Description: Windows: the Service Control Manager ends the agent it started.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProcessHost.h"

// Windows: the Service Control Manager ends the agent it started.
class ScmProcessHost : public ProcessHost
{
public:
    bool takesService() const override { return true; }

    int run(updraft::io::EventLoop& loop, const Serve& serve, bool asService) override;
};
