// +--------------------------------------------------------------------------------------------------+
// | File:        RequirementChanges.h                                                                |
// | Description: Which lines to change to change what a script requires.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FormLines.h"
#include "updraft/uds/FormSource.h"

#include <vector>

namespace updraft::uds
{

// Which lines to change to change what a script requires.
class RequirementChanges
{
public:
    RequirementChanges(const FormLines& lines, const std::vector<FormSource::Requirement>& requirements)
        : m_lines(lines),
          m_requirements(requirements)
    {}

    FormSource::Change add(const FormSource::Requirement& r) const;
    FormSource::Change change(int index, const FormSource::Requirement& to) const;
    FormSource::Change remove(int index) const;

private:
    const FormLines& m_lines;
    const std::vector<FormSource::Requirement>& m_requirements;
};

} // namespace updraft::uds
