// +--------------------------------------------------------------------------------------------------+
// | File:        Outline.h                                                                           |
// | Description: What the script says before the cursor's line, and the names it declares anywhere.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptText.h"
#include "updraft/uds/Lexer.h"

namespace updraft::uds
{

// What the script says before the cursor's line, and the names it declares anywhere.
class Outline
{
    using T = ScriptText;
    using View = std::u16string_view;
    using Words = std::vector<std::string>;

public:
    enum class Where
    {
        Header,
        Block,
        CustomPage
    };

    Outline(View script, std::size_t lineStart);

    Where where = Where::Header;
    bool commented = false;
    Words variables;
    Words defines;
    Words functions;
    Words checks;

private:
    void read(const std::vector<Lexer::Token16>& t);

    Where m_now = Where::Header;
};

} // namespace updraft::uds
