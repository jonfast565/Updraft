// +--------------------------------------------------------------------------------------------------+
// | File:        ChangeField.h                                                                       |
// | Description: One field of a change to a policy or a catalogue.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ChangeType.h"
#include "updraft/base/Json.h"

#include <cstddef>
#include <string>
#include <vector>

namespace updraft::publish
{

// One field of a change to a policy or a catalogue. A change is refused whole when a field is missing, wrong or
// unknown.
struct ChangeField
{
    using Check = std::string (*)(const base::Json& change);

    const char* name;
    ChangeType type;
    bool needed;

    bool fits(const base::Json& value) const;
    static std::string problem(const base::Json& change, const std::string& kind,
                               const std::vector<ChangeField>& fields); // "" = these fields and no others
    static std::string listProblem(const base::Json& list, std::size_t most, Check check);
};

} // namespace updraft::publish
