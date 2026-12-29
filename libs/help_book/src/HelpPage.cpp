#include "updraft/help_book/HelpPage.h"

#include "Sink.h"

#include <md4c-html.h>
#include <regex>
#include <stdexcept>
#include <cstdint>

namespace updraft::help_book
{

std::string HelpPage::body(std::string_view markdown)
{
    static const std::regex topic(R"(\]\(help:([a-z0-9-]+)\))");
    const std::string linked = std::regex_replace(std::string(markdown), topic, "]($1.html)");
    std::string html;

    if (md_html(linked.data(), MD_SIZE(linked.size()), Sink::take, &html, MD_FLAG_NOHTML, 0) != 0)
    {
        throw std::runtime_error("md4c can't read an article");
    }

    return ascii(html);
}

// What is past ASCII becomes a number. Our own files are UTF-8; HelpBook has refused anything else.
std::string HelpPage::ascii(std::string_view html)
{
    std::string out;

    for (std::size_t i = 0; i < html.size(); ++i)
    {
        const auto lead = static_cast<unsigned char>(html[i]);

        if (lead < 0x80)
        {
            out += html[i];
            continue;
        }

        const int more = lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2 : 1;
        char32_t point = lead & (0x3f >> more);

        for (int n = 0; n < more && i + 1 < html.size(); ++n)
        {
            point = (point << 6) | (static_cast<unsigned char>(html[++i]) & 0x3f);
        }

        out += "&#" + std::to_string(std::uint32_t(point)) + ";";
    }

    return out;
}

std::string HelpPage::escaped(std::string_view text)
{
    std::string out;

    for (const char c : text)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += c;
        }
    }

    return ascii(out);
}

std::string HelpPage::summary(std::string_view article)
{
    static const std::regex tag("<[^>]*>");
    const std::string html = body(article.substr(0, article.find("\n\n", article.find_first_not_of('\n'))));
    std::string text = std::regex_replace(html, tag, "");

    text.erase(text.find_last_not_of('\n') + 1);
    return std::regex_replace(text, std::regex("\n"), " ");
}

std::string HelpPage::of(const help::HelpTopic& topic)
{
    const std::string title = escaped(topic.title);
    const std::string head = "<meta name=\"description\" content=\"" +
                             std::regex_replace(summary(topic.text), std::regex("\""), "&quot;") + "\">\n";

    return around(title, head,
                  "<a name=\"" + topic.name +
                      "\"></a>\n<p class=\"way\"><a href=\"index.html\">Updraft Help</a> &#8250; " +
                      escaped(topic.section) + "</p>\n<h1>" + title + "</h1>\n" + body(topic.text));
}

std::string HelpPage::around(std::string_view title, std::string_view head, std::string_view body)
{
    std::string page = "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n"
                       "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\">\n<title>";

    page.append(title).append("</title>\n").append(head);
    page += "<meta name=\"robots\" content=\"index, anchors\">\n<link rel=\"stylesheet\" href=\"help.css\">\n"
            "</head><body>\n";
    return page.append(body) + "</body></html>\n";
}

// Updraft's own colours, as ui_style::Theme has them; square, with thin lines.
std::string HelpPage::style()
{
    return R"(:root { color-scheme: light dark; }
body { font: 14px/1.5 "Segoe UI", Tahoma, Helvetica, sans-serif; margin: 20px 28px 40px; max-width: 46em; color: #14233b; background: #ffffff; }
h1 { font-size: 21px; margin: 0 0 12px; }
h2 { font-size: 17px; margin: 24px 0 8px; padding-top: 12px; border-top: 1px solid #d5dce6; }
h3 { font-size: 14px; margin: 16px 0 2px; }
p { margin: 0 0 8px; }
ol, ul { margin: 0 0 8px; padding-left: 24px; }
li { margin: 3px 0; }
a { color: #1f4fc4; }
.way { font-size: 12px; color: #56627a; }
code { font: 13px Menlo, Consolas, monospace; background: #e6ecf4; padding: 1px 4px; }
img { max-width: 100%; border: 1px solid #d5dce6; margin: 6px 0; }
@media screen and (min-width: 0) { body { font-family: -apple-system, "Segoe UI", sans-serif; } }
@media (prefers-color-scheme: dark) {
  body { color: #e9effa; background: #151d2d; }
  h2, img { border-color: #2f3c55; }
  a { color: #8fb4ff; }
  .way { color: #a3afc4; }
  code { background: #2b3955; }
}
)";
}

} // namespace updraft::help_book
