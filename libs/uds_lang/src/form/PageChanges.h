// +--------------------------------------------------------------------------------------------------+
// | File:        PageChanges.h                                                                       |
// | Description: Which lines to change to change a custom page or one of its fields.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FormLines.h"
#include "updraft/uds/FormSource.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// Which lines to change to change a custom page or one of its fields.
class PageChanges
{
public:
    PageChanges(const FormLines& lines, const std::vector<FormSource::Page>& pages)
        : m_lines(lines),
          m_pages(pages)
    {}

    FormSource::Change addPage(const std::string& title) const;
    FormSource::Change retitle(int page, const std::string& title) const;
    FormSource::Change removePage(int page) const;
    FormSource::Change addField(int page, const std::string& kind) const;
    FormSource::Change change(int page, int field, const FieldIR& to) const;
    FormSource::Change move(int page, int field, int by) const;
    FormSource::Change removeField(int page, int field) const;

private:
    std::string freePageId() const;
    const FormSource::Page* pageAt(int page) const;
    const FormSource::Field* fieldAt(int page, int field) const;

    const FormLines& m_lines;
    const std::vector<FormSource::Page>& m_pages;
};

} // namespace updraft::uds
