// +--------------------------------------------------------------------------------------------------+
// | File:        RtfWriter.h                                                                         |
// | Description: Markdown as the RTF that help compilers for old Windows read: what our articles     |
// |              have, and the text of anything else.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <md4c.h>

#include <string>
#include <string_view>

namespace updraft::help_book
{

// Markdown as the RTF that help compilers for old Windows read: what our articles have, and the text of anything else.
class RtfWriter
{
public:
    static std::string of(std::string_view markdown);
    static std::string escaped(std::string_view text);

private:
    static int enterBlock(MD_BLOCKTYPE type, void* detail, void* self);
    static int leaveBlock(MD_BLOCKTYPE type, void* detail, void* self);
    static int enterSpan(MD_SPANTYPE type, void* detail, void* self);
    static int leaveSpan(MD_SPANTYPE type, void* detail, void* self);
    static int text(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* self);

    std::string item();

    std::string m_out;
    std::string m_link; // the context it leads to, "" for a page of the web
    int m_number = 0;   // of the next item, 0 = no numbers
    bool m_inItem = false;
};

} // namespace updraft::help_book
