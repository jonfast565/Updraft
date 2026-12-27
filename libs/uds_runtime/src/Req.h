// +--------------------------------------------------------------------------------------------------+
// | File:        Req.h                                                                               |
// | Description: One requirement's arguments; arg(i) is "" past the end.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/RequirementIR.h"

#include <cstddef>

namespace updraft::uds::internal
{

// One requirement's arguments; arg(i) is "" past the end.
struct Req
{
    const RequirementIR& ir;

    std::string arg(std::size_t i, const std::string& def = {}) const { return i < ir.args.size() ? ir.args[i] : def; }
};

} // namespace updraft::uds::internal
