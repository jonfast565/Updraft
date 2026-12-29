#include "RtfWriter.h"

#include "updraft/help/HelpLinks.h"
#include "updraft/help_book/WinHelpProject.h"

#include <cstdint>

namespace updraft::help_book
{

std::string RtfWriter::of(std::string_view markdown)
{
    RtfWriter writer;

    MD_PARSER parser = {};
    parser.flags = MD_FLAG_NOHTML;
    parser.enter_block = enterBlock;
    parser.leave_block = leaveBlock;
    parser.enter_span = enterSpan;
    parser.leave_span = leaveSpan;
    parser.text = text;

    md_parse(markdown.data(), MD_SIZE(markdown.size()), &parser, &writer);
    return writer.m_out;
}

// The viewers know no Unicode: an ellipsis becomes three dots, anything else that isn't ASCII a question mark.
std::string RtfWriter::escaped(std::string_view text)
{
    static constexpr std::string_view kEllipsis = "\xE2\x80\xA6";
    std::string out;

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (text.substr(i).starts_with(kEllipsis))
        {
            out += "...";
            i += kEllipsis.size() - 1;
        }
        else if (c == '\\' || c == '{' || c == '}')
        {
            out.append(1, '\\').append(1, c);
        }
        else if (std::uint8_t(c) < 0x80)
        {
            out += c;
        }
        else if (std::uint8_t(c) >= 0xC0) // the first byte of a character
        {
            out += '?';
        }
    }

    return out;
}

std::string RtfWriter::item()
{
    const std::string mark = m_number > 0 ? std::to_string(m_number++) + "." : "-";

    return "\\pard\\plain\\li360\\fi-360\\tx360\\sb40\\f0\\fs18 " + mark + "\\tab ";
}

int RtfWriter::enterBlock(MD_BLOCKTYPE type, void* detail, void* self)
{
    auto& w = *static_cast<RtfWriter*>(self);

    if (type == MD_BLOCK_H)
    {
        const bool part = static_cast<const MD_BLOCK_H_DETAIL*>(detail)->level <= 2;

        w.m_out += part ? "\\pard\\plain\\sb240\\sa60\\f0\\b\\fs22 " : "\\pard\\plain\\sb120\\f0\\b\\fs18 ";
    }

    if (type == MD_BLOCK_OL)
    {
        w.m_number = int(static_cast<const MD_BLOCK_OL_DETAIL*>(detail)->start);
    }

    if (type == MD_BLOCK_UL)
    {
        w.m_number = 0;
    }

    if (type == MD_BLOCK_LI)
    {
        w.m_inItem = true;
        w.m_out += w.item();
    }

    if (type == MD_BLOCK_P && !w.m_inItem)
    {
        w.m_out += "\\pard\\plain\\sb60\\sa60\\f0\\fs18 ";
    }

    return 0;
}

int RtfWriter::leaveBlock(MD_BLOCKTYPE type, void*, void* self)
{
    auto& w = *static_cast<RtfWriter*>(self);

    if (type == MD_BLOCK_LI)
    {
        w.m_inItem = false;
        w.m_out += "\\par\n";
    }

    if (type == MD_BLOCK_H || (type == MD_BLOCK_P && !w.m_inItem))
    {
        w.m_out += "\\par\n";
    }

    return 0;
}

int RtfWriter::enterSpan(MD_SPANTYPE type, void* detail, void* self)
{
    auto& w = *static_cast<RtfWriter*>(self);

    if (type == MD_SPAN_STRONG)
    {
        w.m_out += "{\\b ";
    }

    if (type == MD_SPAN_A)
    {
        const MD_ATTRIBUTE& to = static_cast<const MD_SPAN_A_DETAIL*>(detail)->href;

        w.m_link = WinHelpProject::context(help::HelpLinks::topic({ to.text, to.size }));
        w.m_out += w.m_link.empty() ? "{" : "{\\uldb ";
    }

    return 0;
}

int RtfWriter::leaveSpan(MD_SPANTYPE type, void*, void* self)
{
    auto& w = *static_cast<RtfWriter*>(self);

    if (type == MD_SPAN_STRONG || type == MD_SPAN_A)
    {
        w.m_out += '}';
    }

    if (type == MD_SPAN_A && !w.m_link.empty())
    {
        w.m_out += "{\\v " + w.m_link + "}"; // hidden text right after it: where it leads
    }

    return 0;
}

int RtfWriter::text(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* self)
{
    auto& w = *static_cast<RtfWriter*>(self);

    w.m_out += type == MD_TEXT_SOFTBR ? " " : type == MD_TEXT_BR ? "\\line " : escaped({ text, size });

    return 0;
}

} // namespace updraft::help_book
