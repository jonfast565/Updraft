// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptWork.h                                                                        |
// | Description: The signed script that is running.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class ScriptThread;

// The signed script that is running.
class ScriptWork : public Work
{
public:
    explicit ScriptWork(const std::unique_ptr<ScriptThread>& scripts)
        : m_scripts(scripts)
    {}

    const char* name() const override { return "script"; }

    bool holds(const WorkRef& work) const override;
    WorkAnswer stop(const WorkRef& work) override;
    WorkAnswer pause(const WorkRef& work) override;
    WorkAnswer resume(const WorkRef& work) override;
    void list(base::Json* all) const override;
    std::string inTheWay() const override;

private:
    const std::unique_ptr<ScriptThread>& m_scripts;
};

} // namespace updraft::agent
