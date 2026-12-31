// +--------------------------------------------------------------------------------------------------+
// | File:        FormReader.h                                                                        |
// | Description: Finds the custom pages and the `Requires` lines of a script, and says which of them |
// |              a form may change.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FormLines.h"
#include "updraft/uds/FormSource.h"

#include <vector>

namespace updraft::uds
{

// Finds the custom pages and the `Requires` lines of a script, and says which of them a form may change.
class FormReader
{
public:
    explicit FormReader(const FormLines& lines);

    std::vector<FormSource::Page> takePages() { return std::move(m_pages); }

    std::vector<FormSource::Requirement> takeRequirements() { return std::move(m_requirements); }

private:
    void readPage(int line);
    void readField(int line, FormSource::Page* page) const;
    void readRequirement(int line);

    const FormLines& m_lines;
    std::vector<FormSource::Page> m_pages;
    std::vector<FormSource::Requirement> m_requirements;
};

} // namespace updraft::uds
