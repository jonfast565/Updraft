#pragma once
#include "Project.h"

namespace conventions {

// Counts what a rewrite has to deal with, and what it could not decide by itself.
class Survey {
public:
    static void print(const Project &project);
};

} // namespace conventions
