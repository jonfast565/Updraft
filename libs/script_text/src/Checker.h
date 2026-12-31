// +--------------------------------------------------------------------------------------------------+
// | File:        Checker.h                                                                           |
// | Description: Looks through a script for what is likely to go wrong or cannot be seen in an       |
// |              editor.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "HiddenChar.h"
#include "updraft/script_text/ScriptLanguageDef.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptWarning.h"

namespace updraft::fleet
{

class Checker
{
    using Kind = ScriptWarning::Kind;

    static bool isShell(std::string_view id) { return id == "sh" || id == "bash" || id == "zsh"; }

    // What an editor does not show, or shows as something else.
    static inline const HiddenChar kHidden[] =
    {
        {
            "\xC2\xA0",
            "a no-break space (it looks like a space, but is not one to the interpreter)"
        },
        {
            "\xE2\x80\x8B",
            "a zero-width space"
        },
        {
            "\xE2\x80\x8C",
            "a zero-width character"
        },
        {
            "\xE2\x80\x8D",
            "a zero-width character"
        },
        {
            "\xE2\x81\xA0",
            "a zero-width character"
        },
        {
            "\xEF\xBB\xBF",
            "a byte order mark"
        },
        {
            "\xE2\x80\x8E",
            "a text direction mark"
        },
        {
            "\xE2\x80\x8F",
            "a text direction mark"
        },
        {
            "\xD8\x9C",
            "a text direction mark"
        },
        {
            "\xE2\x80\xAA",
            "a text direction control"
        },
        {
            "\xE2\x80\xAB",
            "a text direction control"
        },
        {
            "\xE2\x80\xAC",
            "a text direction control"
        },
        {
            "\xE2\x80\xAD",
            "a text direction control"
        },
        {
            "\xE2\x80\xAE",
            "a text direction control"
        },
        {
            "\xE2\x81\xA6",
            "a text direction control"
        },
        {
            "\xE2\x81\xA7",
            "a text direction control"
        },
        {
            "\xE2\x81\xA8",
            "a text direction control"
        },
        {
            "\xE2\x81\xA9",
            "a text direction control"
        },
        {
            "\xE2\x80\xA8",
            "a line separator the interpreter does not see as a new line"
        },
    };

    static std::string hiddenIn(std::string_view line);

public:
    Checker(std::string_view id, std::string_view body, std::vector<ScriptWarning>* out)
        : m_id(id),
          m_def(ScriptLanguages::find(id)),
          m_body(body),
          m_out(out)
    {}

    void run(const std::vector<std::string>& platforms, std::size_t most);

private:
    void add(Kind kind, int line, std::string text) { m_out->push_back({ kind, line, std::move(text) }); }

    std::string name() const { return m_def ? m_def->name : std::string(m_id); }

    void lineEndings();

    void shebang();

    void platformsWithout(const std::vector<std::string>& platforms);

    void line(std::string_view text, int number, std::size_t most);

    std::string_view m_id;
    const ScriptLanguageDef* m_def;
    std::string_view m_body;
    std::vector<ScriptWarning>* m_out;
    std::size_t m_hidden = 0;
    std::size_t m_module = 0;
    std::size_t m_secret = 0;
};

} // namespace updraft::fleet
