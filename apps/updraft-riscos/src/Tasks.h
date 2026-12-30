// +--------------------------------------------------------------------------------------------------+
// | File:        Tasks.h                                                                             |
// | Description: The applications of the desktop, as the Task Manager lists them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Programs.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::riscos
{

// The applications of the desktop, as the Task Manager lists them. It asks one to quit as that one does.
class Tasks : public legacy::Programs
{
public:
    static constexpr const char* kOwnName = "Updraft";

    std::optional<std::vector<legacy::Program>> list(const std::vector<std::string>& services) override;
    std::string end(const legacy::Program& program, bool force) override;

    static int another(int own); // the handle of another Updraft, 0 = there is none

private:
    struct Task
    {
        int handle = 0;
        std::string name;
        int bytes = 0;
        bool module = false; // a part of the system, or something that lives like one
    };

    static std::string id(const Task& task) { return std::to_string(task.handle) + ":" + task.name; }

    static std::optional<std::vector<Task>> all();
};

} // namespace updraft::riscos
