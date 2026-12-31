// +--------------------------------------------------------------------------------------------------+
// | File:        PageReader.h                                                                        |
// | Description: The pages of the setup wizard: the built-in ones, and a script's own with their     |
// |              fields.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LineReader.h"
#include "updraft/uds/PageIR.h"

#include <set>
#include <string>

namespace updraft::uds
{

// The pages of the setup wizard: the built-in ones, and a script's own with their fields.
class PageReader : public LineReader
{
public:
    explicit PageReader(ScriptUnit& unit)
        : LineReader(unit)
    {}

    void page(const Line& l, Words t, const std::string& suffixOs);
    void pageEnd(const Line& l);
    void field(const Line& l, const Words& t);
    void finish(const Line& last); // of the script

private:
    // Page custom "id" ["Title"] [/validate Function]
    void beginCustomPage(const Line& l, Words& t, const std::string& suffixOs);
    // Field <kind> VAR "label" ["default"] [/required] [/pattern "re"] [/options "a|b|c"] [/if CHECKVAR]
    void customField(const Line& l, const Words& t);
    // Kind and variable, its texts, and what fits only some kinds. False: it was reported.
    bool fieldVariable(const Line& l, const Words& pos, FieldIR* field);
    bool fieldTexts(const Line& l, const Words& pos, FieldIR* field);
    bool fieldChoices(const Line& l, const Words& pos, FieldIR* field);
    bool fieldFlags(const Line& l, const Words& t, FieldIR* field, Words* pos);
    bool fieldCondition(const Line& l, const Word& word, FieldIR* field);
    bool fieldPattern(const Line& l, const Word& word, FieldIR* field);

    PageIR m_page; // the `Page custom` being filled by Field lines
    bool m_open = false;
    bool m_skipped = false; // Page.<os> custom for another OS: fields are parsed and dropped
    std::set<std::string> m_ids;
};

} // namespace updraft::uds
