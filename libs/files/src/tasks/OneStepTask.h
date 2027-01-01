#pragma once
#include "updraft/files/Task.h"

namespace updraft::files
{

// Makes a folder, or gives something another name.
class OneStepTask : public Task
{
public:
    OneStepTask(Around around, Operation operation)
        : Task(around, std::move(operation))
    {}

    Turn step() override;

private:
    std::string rename() const;
};

} // namespace updraft::files
