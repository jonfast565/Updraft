// +--------------------------------------------------------------------------------------------------+
// | File:        FormSource.h                                                                        |
// | Description: The custom pages and the `Requires` lines of a script as text: where each is and    |
// |              what it says, and which lines to change to change it.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/FieldIR.h"
#include "updraft/uds_lang/Export.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::uds
{

class FormLines;

// The custom pages and the `Requires` lines of a script as text: where each is and what it says, and which lines to
// change to change it. The script stays the only source: every other line, comments included, is left as it is.
class UPDRAFT_UDS_LANG_EXPORT FormSource
{
public:
    struct Field
    {
        int line = 0;         // from 1
        FieldIR ir;           // as written: $VARS and ${DEFINES} are not expanded
        bool editable = true; // false: only by hand (it goes over several lines, or this doesn't understand it)
    };

    struct Page
    {
        // the lines of `Page custom` and `PageEnd`
        int first = 0;
        int last = 0;
        std::string id;
        std::string title;
        std::vector<Field> fields;
        bool editable = true; // false: in a macro, or without its end
    };

    struct Requirement
    {
        int line = 0;
        std::string kind;                // os, desktop, diskspace, memory, runtime, command or check
        std::vector<std::string> values; // as written: "macos>=12", "500MB"
        std::vector<std::pair<std::string, std::string>> flags; // "/dir", "$INSTDIR"
        bool always = true;                                     // false: inside an !if
        bool editable = true;
    };

    // Line `line` is replaced by `lines`: none removes it.
    struct Edit
    {
        int line = 0;
        std::vector<std::string> lines;
    };

    struct UPDRAFT_UDS_LANG_EXPORT Change
    {
        std::string error;       // why it can't be done; "" when it can
        std::vector<Edit> edits; // by line, each line at most once

        bool ok() const { return error.empty(); }

        static Change refused(std::string why);
        static Change byHand(); // the script says it in a way a form can't change
    };

    explicit FormSource(std::string_view script); // UTF-8, lines ending in '\n'

    const std::vector<Page>& pages() const { return m_pages; }

    const std::vector<Requirement>& requirements() const { return m_requirements; }

    std::string programName() const; // of `Name`, else `Product`
    std::string shown(
        const std::string& text) const; // with the ${DEFINES}, $NAME and $VERSION it can tell, as a person will see it

    Change addPage(const std::string& title) const; // with one field, as a page needs one
    Change retitle(int page, const std::string& title) const;
    Change removePage(int page) const;
    Change addField(int page, const std::string& kind) const;    // at the end, with a variable of its own
    Change change(int page, int field, const FieldIR& to) const; // a new variable name is changed everywhere
    Change move(int page, int field, int by) const;              // -1 up, 1 down
    Change removeField(int page, int field) const;               // and its variable when nothing else uses it

    Change addRequirement(const Requirement& r) const;
    Change changeRequirement(int index, const Requirement& to) const;
    Change removeRequirement(int index) const;

    static std::string apply(std::string_view script, const std::vector<Edit>& edits);

    ~FormSource();
    FormSource(const FormSource&) = delete;
    FormSource& operator=(const FormSource&) = delete;

private:
    std::unique_ptr<const FormLines> m_lines;
    std::vector<Page> m_pages;
    std::vector<Requirement> m_requirements;
};

} // namespace updraft::uds
