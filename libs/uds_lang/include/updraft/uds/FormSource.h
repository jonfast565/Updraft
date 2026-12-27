// +--------------------------------------------------------------------------------------------------+
// | File:        FormSource.h                                                                        |
// | Description: The custom pages and the `Requires` lines of a script as text: where each is and    |
// |              what it says, and which lines to change to change it.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/FieldIR.h"
#include "updraft/uds_lang/Export.h"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::uds
{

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
        std::string kind;                                       // os, diskspace, memory, runtime, command or check
        std::vector<std::string> values;                        // as written: "macos>=12", "500MB"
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

    struct Change
    {
        std::string error;       // why it can't be done; "" when it can
        std::vector<Edit> edits; // by line, each line at most once

        bool ok() const { return error.empty(); }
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

private:
    struct Line;
    class Draft;
    void read();
    void readPage(int line);
    void readField(int line, Page* page) const;
    void readRequirement(int line);
    std::string header(const char* command) const; // its value, as written
    bool declared(const std::string& variable) const;
    std::string freeVariable(const std::string& kind) const;
    std::string freePageId() const;
    std::string checkField(const FieldIR& f) const;
    const Page* pageAt(int page) const;
    const Field* fieldAt(int page, int field) const;
    void declare(const std::string& variable, Draft* d) const;
    void undeclare(const std::string& variable, Draft* d) const;
    // Adds the line once for each time it declares the variable; false: can't tell, or something else declares it.
    bool declarationsAt(int number, const std::string& variable, const Draft& d, std::vector<int>* declarations) const;
    static std::string otherVariables(const Line& declaration, const std::string& variable);
    std::string filledIn(std::string text) const; // once: what comes in may have more to fill in
    void rename(const std::string& from, const std::string& to, Draft* d) const;

    std::vector<Line> m_lines;
    std::vector<Page> m_pages;
    std::vector<Requirement> m_requirements;

public:
    ~FormSource();
    FormSource(const FormSource&) = delete;
    FormSource& operator=(const FormSource&) = delete;

private:
    static std::string utf8(std::u16string_view s);
    static bool nameChar(char16_t c);
    static bool validName(const std::string& s);
    static std::string quoted(const std::string& text);
    static std::vector<std::size_t> references(std::u16string_view code, const std::string& variable);
    static FormSource::Change refused(std::string why);
    static std::string fieldText(const std::string& command, const FieldIR& f);
    static bool readsBack(const std::string& line, const std::vector<std::string>& words);
    static std::vector<std::string> wordsOf(const FieldIR& f);
    static std::string requirementText(const std::string& command, const FormSource::Requirement& r);
    static std::string checkRequirement(const FormSource::Requirement& r);
};

} // namespace updraft::uds
