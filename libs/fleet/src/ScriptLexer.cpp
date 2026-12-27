#include "updraft/fleet/ScriptLexer.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <set>
#include <unordered_set>

namespace updraft::fleet
{

using T = ScriptToken;
using State = ScriptLexState;
using View = std::u16string_view;

struct ScriptLexer::Rules
{
    enum class Vars
    {
        None,
        Shell,
        PowerShell,
        Batch,
        Perl,
        Ruby
    };
    enum class Here
    {
        None,
        Shell,
        PowerShell,
        Perl,
        Ruby
    };

    struct Quote
    {
        View open, close;
        char16_t escape;
        bool doubled, manyLines;
    };

    struct Block
    {
        View open, close;
        bool atLineStart, nests;
        T kind;
    };

    std::vector<std::string> ids;
    std::vector<std::string> keywords, builtins;
    std::unordered_set<std::string> keywordSet, builtinSet; // the same, in lower case where case does not count
    bool ignoreCase = false;
    std::vector<View> comments;
    bool commentStartsWord = false; // shells: a # inside a word is not a comment
    std::vector<Quote> quotes;
    std::vector<Block> blocks;
    std::vector<View> endMarks; // a line that ends the program: the rest of the file is data
    Vars vars = Vars::None;
    Here here = Here::None;
    View operators;
    View wordExtra;               // characters besides letters, digits and _ that go on a word
    char16_t escape = 0;          // outside strings: takes the next character as it is
    std::vector<View> quoteWords; // perl: q, qq, m, s ... followed by a delimiter
    bool regexes = false;         // a / where a value is expected starts a pattern
    bool percentQuotes = false;   // ruby: %w[...]
    bool dashWords = false;       // PowerShell: -eq is an operator, -Name a parameter, Get-Item a command
    bool batchLines = false;      // rem and :label
    bool decorators = false;      // python: @name
};

namespace
{

using Rules = ScriptLexer::Rules;

bool isDigit(char16_t c)
{
    return c >= u'0' && c <= u'9';
}

bool isAlpha(char16_t c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'_' || c >= 0x80;
}

bool isWord(char16_t c)
{
    return isAlpha(c) || isDigit(c);
}

bool isSpace(char16_t c)
{
    return c == u' ' || c == u'\t' || c == u'\r';
}

bool in(View set, char16_t c)
{
    return set.find(c) != View::npos;
}

char16_t closerOf(char16_t c)
{
    return c == u'(' ? u')' : c == u'[' ? u']' : c == u'{' ? u'}' : c == u'<' ? u'>' : c;
}

std::vector<std::string> list(const char* words)
{
    std::vector<std::string> out = base::Text::split(words, ' ');
    out.erase(std::remove(out.begin(), out.end(), std::string()), out.end());
    std::sort(out.begin(), out.end());
    return out;
}

// ---- the languages: edit a table to change what is coloured ---------------------------------------------------------

Rules shellRules()
{
    Rules r;
    r.ids = { "sh", "bash", "zsh" };
    r.keywords = list(
        "if then else elif fi for while until do done case esac in function select return exit break continue local export readonly declare "
        "typeset set unset shift trap source");
    r.builtins = list(
        "echo printf cd test read eval exec cat grep sed awk curl wget rm mv cp mkdir rmdir chmod chown sudo systemctl launchctl brew apt apt-get "
        "dnf yum tar uname df du ps kill ls touch find xargs date sleep which command tee head tail sort uniq cut tr wc ln id hostname defaults "
        "softwareupdate pkill mktemp basename dirname getopts wait pwd true false");
    r.comments = { u"#" };
    r.commentStartsWord = true;

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            true
        },
        {
            u"'",
            u"'",
            0,
            false,
            true
        }
    };

    r.vars = Rules::Vars::Shell;
    r.here = Rules::Here::Shell;
    r.operators = u"[]&|;<>=!";
    r.wordExtra = u"-./+~";
    r.escape = u'\\';
    return r;
}

Rules powerShellRules()
{
    Rules r;
    r.ids = { "powershell", "pwsh" };
    r.keywords = list(
        "if elseif else foreach for while do until switch function filter param begin process end try catch finally throw return exit break continue "
        "trap in class enum using data default");
    r.ignoreCase = true;
    r.comments = { u"#" };

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            u'`',
            true,
            true
        },
        {
            u"'",
            u"'",
            0,
            true,
            true
        }
    };

    r.blocks =
    {
        {
            u"<#",
            u"#>",
            false,
            false,
            T::Comment
        }
    };

    r.vars = Rules::Vars::PowerShell;
    r.here = Rules::Here::PowerShell;
    r.operators = u"|;&<>=!";
    r.escape = u'`';
    r.dashWords = true;
    return r;
}

Rules batchRules()
{
    Rules r;
    r.ids = { "cmd" };
    r.keywords = list(
        "if else for in do goto call exit setlocal endlocal enabledelayedexpansion enableextensions not exist defined errorlevel equ neq lss leq gtr geq");
    r.builtins = list(
        "echo set copy move del dir mkdir md rmdir rd type cd cls pause start title ver xcopy robocopy reg net sc taskkill tasklist findstr find where "
        "powershell msiexec shutdown ping ipconfig wmic schtasks timeout icacls attrib ren pushd popd");
    r.ignoreCase = true;

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            0,
            false,
            false
        }
    };

    r.vars = Rules::Vars::Batch;
    r.operators = u"&|<>=";
    r.escape = u'^';
    r.batchLines = true;
    return r;
}

Rules pythonRules()
{
    Rules r;
    r.ids = { "python3" };
    r.keywords = list(
        "and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass "
        "raise return try while with yield None True False");
    r.builtins = list(
        "print len range open str int float list dict set tuple bool bytes isinstance enumerate zip sorted sum min max any all map filter input type "
        "repr super getattr setattr hasattr abs round reversed iter next");
    r.comments = { u"#" };

    r.quotes =
    {
        {
            u"\"\"\"",
            u"\"\"\"",
            u'\\',
            false,
            true
        },
        {
            u"'''",
            u"'''",
            u'\\',
            false,
            true
        },
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            false
        },
        {
            u"'",
            u"'",
            u'\\',
            false,
            false
        }
    };

    r.operators = u"+-*/%=<>!&|^~";
    r.decorators = true;
    return r;
}

Rules perlRules()
{
    Rules r;
    r.ids = { "perl" };
    r.keywords = list(
        "if elsif else unless while until for foreach do last next redo return sub my our local use no package require and or not xor eq ne lt gt le ge "
        "cmp x BEGIN END given when default state");
    r.builtins = list(
        "print printf say open close die warn push pop shift unshift splice split join keys values each exists delete defined undef ref bless scalar "
        "chomp chop lc uc lcfirst ucfirst length substr index rindex sprintf sort reverse grep map system exec exit eval unlink rename mkdir rmdir "
        "opendir readdir closedir stat chdir chmod chown time localtime gmtime sleep wantarray binmode eof read seek select kill wait");
    r.comments = { u"#" };

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            true
        },
        {
            u"'",
            u"'",
            u'\\',
            false,
            true
        },
        {
            u"`",
            u"`",
            u'\\',
            false,
            true
        }
    };

    r.blocks =
    {
        {
            u"=",
            u"=cut",
            true,
            false,
            T::Comment
        }
    };

    r.endMarks = { u"__END__", u"__DATA__" };
    r.vars = Rules::Vars::Perl;
    r.here = Rules::Here::Perl;
    r.operators = u"+-*/%=<>!&|^~.?:";
    r.quoteWords = { u"q", u"qq", u"qw", u"qr", u"qx", u"m", u"s", u"tr", u"y" };
    r.regexes = true;
    return r;
}

Rules rubyRules()
{
    Rules r;
    r.ids = { "ruby" };
    r.keywords = list(
        "alias and begin BEGIN break case class def do else elsif end END ensure false for if in module next nil not or redo rescue retry return self "
        "super then true undef unless until when while yield");
    r.builtins = list(
        "puts print p require require_relative raise loop lambda proc attr_reader attr_writer attr_accessor include extend format printf gets sleep "
        "system exec exit abort warn catch throw rand freeze File Dir IO ENV ARGV Hash Array String Integer Float Time");
    r.comments = { u"#" };

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            true
        },
        {
            u"'",
            u"'",
            u'\\',
            false,
            true
        },
        {
            u"`",
            u"`",
            u'\\',
            false,
            true
        }
    };

    r.blocks =
    {
        {
            u"=begin",
            u"=end",
            true,
            false,
            T::Comment
        }
    };

    r.endMarks = { u"__END__" };
    r.vars = Rules::Vars::Ruby;
    r.here = Rules::Here::Ruby;
    r.operators = u"+-*/%=<>!&|^~?:";
    r.regexes = true;
    r.percentQuotes = true;
    return r;
}

Rules nodeRules()
{
    Rules r;
    r.ids = { "node" };
    r.keywords = list(
        "async await break case catch class const continue debugger default delete do else export extends finally for function if import in instanceof "
        "let new of return static super switch this throw try typeof var void while with yield null true false undefined");
    r.builtins = list(
        "console require module exports process Buffer JSON Math Object Array String Number Boolean Date Map Set Promise RegExp Error Symbol parseInt "
        "parseFloat setTimeout setInterval setImmediate clearTimeout clearInterval fetch __dirname __filename globalThis");
    r.comments = { u"//", u"#!" };

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            false
        },
        {
            u"'",
            u"'",
            u'\\',
            false,
            false
        },
        {
            u"`",
            u"`",
            u'\\',
            false,
            true
        }
    };

    r.blocks =
    {
        {
            u"/*",
            u"*/",
            false,
            false,
            T::Comment
        }
    };

    r.operators = u"+-*/%=<>!&|^~?:";
    r.regexes = true;
    return r;
}

Rules appleScriptRules()
{
    Rules r;
    r.ids = { "osascript" };
    r.keywords = list(
        "on end tell to of the if then else repeat with from while until times in set get copy return try error exit my its it as is and or not global "
        "local property script considering ignoring timeout transaction given where whose every some first last contains equal greater less than "
        "starts ends");
    r.builtins = list(
        "do shell display dialog alert notification activate quit delay log open close make new delete count run launch round random current date path "
        "POSIX file alias application text item items true false missing value result tab quoted form");
    r.ignoreCase = true;
    r.comments = { u"--", u"#" };

    r.quotes =
    {
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            true
        }
    };

    r.blocks =
    {
        {
            u"(*",
            u"*)",
            false,
            true,
            T::Comment
        }
    };

    r.operators = u"+-*/=<>&^";
    return r;
}

const std::vector<Rules>& rulesTable()
{
    static const std::vector<Rules> table = []
    {
        std::vector<Rules> t
        {
            shellRules(), powerShellRules(), batchRules(), pythonRules(), perlRules(), rubyRules(), nodeRules(),
            appleScriptRules()
        };

        for (Rules& r : t)
        {
            for (const std::string& w : r.keywords)
            {
                r.keywordSet.insert(r.ignoreCase ? base::Text::lower(w) : w);
            }

            for (const std::string& w : r.builtins)
            {
                r.builtinSet.insert(r.ignoreCase ? base::Text::lower(w) : w);
            }
        }

        return t;
    }();
    return table;
}

// ---- one line -------------------------------------------------------------------------------------------------------

// Reads one line. Every step moves on by at least one character and a failed look ahead is not tried again on the same
// line, so the work is proportional to the length.
class Line
{
public:
    Line(const Rules& r, View text, State* state)
        : m_r(r),
          m_s(text),
          m_st(state)
    {}

    std::vector<ScriptSpan> read()
    {
        if (m_st->in == State::In::Rest)
        {
            add(0, m_s.size(), T::Comment);
            return std::move(m_out);
        }

        if (m_st->in == State::In::HereDoc)
        {
            hereDocLine();
            return std::move(m_out);
        }

        if (m_st->in == State::In::Block)
        {
            resumeBlock();
        }
        else if (m_st->in == State::In::Quote)
        {
            resumeQuote();
        }

        while (m_st->in == State::In::Code && m_at < m_s.size())
        {
            step();
        }

        if (m_st->in == State::In::Code && !m_st->pending.empty())
        {
            m_st->in = State::In::HereDoc;
        }

        return std::move(m_out);
    }

private:
    char16_t at(std::size_t i) const { return i < m_s.size() ? m_s[i] : u'\0'; }

    bool starts(std::size_t i, View what) const
    {
        return !what.empty() && i <= m_s.size() && m_s.compare(i, what.size(), what) == 0;
    }

    void add(std::size_t from, std::size_t to, T kind)
    {
        if (to > from)
        {
            m_out.push_back({ int(from), int(to - from), kind });
        }
    }

    // A span from the current position to `to`; `value` = a / after it divides.
    bool take(std::size_t to, T kind, bool value)
    {
        add(m_at, to, kind);
        m_at = to;
        m_value = value;
        return true;
    }

    void step()
    {
        using Step = bool (Line::*)();

        static const Step steps[] =
        {
            &Line::space, &Line::batchLine, &Line::endMark, &Line::block, &Line::comment, &Line::hereDoc,
            &Line::escaped, &Line::quoteWord, &Line::percentQuote, &Line::quote, &Line::variable, &Line::decorator,
            &Line::regex, &Line::number, &Line::dashWord, &Line::word, &Line::operators
        };

        for (const Step s : steps)
        {
            if ((this->*s)())
            {
                return;
            }
        }

        m_value = m_s[m_at] == u')' || m_s[m_at] == u']' || m_s[m_at] == u'}';
        ++m_at;
    }

    bool space()
    {
        if (!isSpace(m_s[m_at]))
        {
            return false;
        }

        while (isSpace(at(m_at)))
        {
            ++m_at;
        }

        return true;
    }

    bool onlySpaceBefore()
    {
        if (m_firstWord == View::npos)
        {
            for (m_firstWord = 0; isSpace(at(m_firstWord));)
            {
                ++m_firstWord;
            }
        }

        return m_at <= m_firstWord;
    }

    bool batchLine()
    {
        if (!m_r.batchLines || !onlySpaceBefore())
        {
            return false;
        }

        const bool rem = m_s.size() >= m_at + 3 && (at(m_at) | 32) == u'r' && (at(m_at + 1) | 32) == u'e' &&
                         (at(m_at + 2) | 32) == u'm' && !isWord(at(m_at + 3));
        if (rem || starts(m_at, u"::"))
        {
            return take(m_s.size(), T::Comment, false);
        }

        if (m_s[m_at] != u':')
        {
            return false;
        }

        const std::size_t to = name(m_at + 1, u".-");
        return to > m_at + 1 && take(to, T::Name, false);
    }

    bool endMark()
    {
        if (m_at != 0)
        {
            return false;
        }

        for (const View mark : m_r.endMarks)
        {
            if (!starts(0, mark) || m_s.size() != mark.size())
            {
                continue;
            }

            *m_st = {};
            m_st->in = State::In::Rest;
            return take(m_s.size(), T::Keyword, false);
        }

        return false;
    }

    bool block()
    {
        for (const Rules::Block& b : m_r.blocks)
        {
            if (!starts(m_at, b.open) || (b.atLineStart && m_at != 0))
            {
                continue;
            }

            if (b.atLineStart && b.open.size() == 1 && !isAlpha(at(1)))
            {
                continue; // perl: "=head1", not "= 3"
            }

            m_st->in = State::In::Block;
            m_st->open = b.nests ? std::u16string(b.open) : std::u16string();
            m_st->close = b.close;
            m_st->lineStart = b.atLineStart;
            m_st->depth = 1;
            m_st->kind = b.kind;
            const std::size_t from = m_at;
            m_at += b.atLineStart ? 0 : b.open.size();
            closeBlock();
            add(from, m_at, b.kind);
            return true;
        }

        return false;
    }

    void resumeBlock()
    {
        const T kind = m_st->kind;
        closeBlock();
        add(0, m_at, kind);
    }

    // Moves past the end of the block, or to the end of the line when it goes on.
    void closeBlock()
    {
        if (m_st->lineStart)
        {
            const bool ends = starts(0, m_st->close);
            m_at = m_s.size();

            if (ends)
            {
                leave();
            }

            return;
        }

        while (m_at < m_s.size())
        {
            if (starts(m_at, m_st->close))
            {
                m_at += m_st->close.size();

                if (--m_st->depth == 0)
                {
                    leave();
                    return;
                }
            }
            else if (starts(m_at, m_st->open))
            {
                m_at += m_st->open.size();
                ++m_st->depth;
            }
            else
            {
                ++m_at;
            }
        }
    }

    void leave()
    {
        std::vector<State::HereDoc> pending = std::move(m_st->pending);
        *m_st = {};
        m_st->pending = std::move(pending);
        m_value = true;
    }

    bool comment()
    {
        for (const View c : m_r.comments)
        {
            if (!starts(m_at, c))
            {
                continue;
            }

            if (c == u"#!" && m_at != 0)
            {
                continue;
            }

            if (m_r.commentStartsWord && m_at > 0 && !isSpace(m_s[m_at - 1]) && !in(u";&|()", m_s[m_at - 1]))
            {
                continue;
            }

            return take(m_s.size(), T::Comment, false);
        }

        return false;
    }

    bool escaped()
    {
        if (!m_r.escape || m_s[m_at] != m_r.escape)
        {
            return false;
        }

        m_at = std::min(m_at + 2, m_s.size());
        m_value = true;
        return true;
    }

    // ---- strings

    void openQuote(View open, View close, char16_t escape, bool doubled, bool manyLines, int parts)
    {
        m_st->in = State::In::Quote;
        m_st->open = open;
        m_st->close = close;
        m_st->escape = escape;
        m_st->doubled = doubled;
        m_st->manyLines = manyLines;
        m_st->parts = parts;
        m_st->depth = 1;
        m_st->kind = T::String;
    }

    bool quote()
    {
        for (const Rules::Quote& q : m_r.quotes)
        {
            if (!starts(m_at, q.open))
            {
                continue;
            }

            const std::size_t from = m_at;
            openQuote({}, q.close, q.escape, q.doubled, q.manyLines, 0);
            m_at += q.open.size();
            finishQuote(from);
            return true;
        }

        return false;
    }

    void resumeQuote() { finishQuote(0); }

    void finishQuote(std::size_t from)
    {
        const bool closed = closeQuote();

        while (closed && m_flags && isAlpha(at(m_at)) && at(m_at) < 0x80)
        {
            ++m_at; // m{x}gi
        }

        m_flags = false;
        add(from, m_at, T::String);

        if (closed || (!m_st->manyLines && !m_escapedEnd))
        {
            leave(); // an unclosed one-line string ends with its line
        }
    }

    bool closeQuote()
    {
        m_escapedEnd = false;

        if (m_st->lineStart)
        { // a PowerShell here-string: its end is the first thing on a line
            if (m_at != 0 || !starts(0, m_st->close))
            {
                m_at = m_s.size();
                return false;
            }

            m_at = m_st->close.size();
            return true;
        }

        while (m_at < m_s.size())
        {
            if (m_st->escape && m_s[m_at] == m_st->escape)
            {
                m_escapedEnd = m_at + 1 >= m_s.size();
                m_at = std::min(m_at + 2, m_s.size());
            }
            else if (starts(m_at, m_st->close))
            {
                m_at += m_st->close.size();

                if (m_st->doubled && starts(m_at, m_st->close))
                {
                    m_at += m_st->close.size();
                    continue;
                }

                if (--m_st->depth == 0 && !nextPart())
                {
                    return true;
                }
            }
            else if (starts(m_at, m_st->open))
            {
                ++m_st->depth;
                ++m_at;
            }
            else
            {
                ++m_at;
            }
        }

        return false;
    }

    // perl's s{a}{b} and s/a/b/: the second part starts at once, or after its own opening bracket.
    bool nextPart()
    {
        if (m_st->parts == 0)
        {
            return false;
        }

        --m_st->parts;
        m_st->depth = 1;

        if (m_st->open.empty())
        {
            return true;
        }

        std::size_t i = m_at;

        while (isSpace(at(i)))
        {
            ++i;
        }

        if (!starts(i, m_st->open))
        {
            return false;
        }

        m_at = i + 1;
        return true;
    }

    // A quote with the delimiter at `d`; brackets pair up and nest.
    bool delimited(std::size_t d, int parts)
    {
        const char16_t open = m_s[d], close = closerOf(open);
        const std::size_t from = m_at;
        openQuote(open == close ? View() : View(&open, 1), View(&close, 1), u'\\', false, true, parts);
        m_at = d + 1;
        m_flags = true;
        finishQuote(from);
        return true;
    }

    bool quoteWord()
    {
        if (m_r.quoteWords.empty() || !isAlpha(m_s[m_at]))
        {
            return false;
        }

        if (m_at > 0 && (isWord(m_s[m_at - 1]) || in(u"$@%&->:{", m_s[m_at - 1])))
        {
            return false;
        }

        std::size_t to = m_at;

        while (isWord(at(to)) && to - m_at < 3)
        {
            ++to;
        }

        const View w = m_s.substr(m_at, to - m_at);

        if (isWord(at(to)) || std::find(m_r.quoteWords.begin(), m_r.quoteWords.end(), w) == m_r.quoteWords.end())
        {
            return false;
        }

        std::size_t d = to;

        while (isSpace(at(d)))
        {
            ++d;
        }

        if (d >= m_s.size() || isWord(m_s[d]) || in(u"=,;)}", m_s[d]) || (m_s[d] == u'#' && d != to))
        {
            return false;
        }

        return delimited(d, w == u"s" || w == u"tr" || w == u"y" ? 1 : 0);
    }

    bool percentQuote()
    {
        if (!m_r.percentQuotes || m_s[m_at] != u'%' || m_at + 2 >= m_s.size())
        {
            return false;
        }

        return in(u"wWiIqQrx", m_s[m_at + 1]) && in(u"([{<|/!", m_s[m_at + 2]) && delimited(m_at + 2, 0);
    }

    bool regex()
    {
        if (!m_r.regexes || m_s[m_at] != u'/' || m_value || m_noRegex)
        {
            return false;
        }

        bool set = false;
        for (std::size_t i = m_at + 1; i < m_s.size(); ++i)
        {
            const char16_t c = m_s[i];

            if (c == u'\\')
            {
                ++i;
                continue;
            }

            if (c == u'[')
            {
                set = true;
            }
            else if (c == u']')
            {
                set = false;
            }
            else if (c == u'/' && !set)
            {
                for (++i; isAlpha(at(i)) && at(i) < 0x80;)
                {
                    ++i;
                }

                return take(i, T::String, true);
            }
        }

        m_noRegex = true; // nothing closes it on this line; the next / need not look again
        return false;
    }

    // ---- here-documents

    bool hereDoc()
    {
        if (m_r.here == Rules::Here::None)
        {
            return false;
        }

        if (m_r.here == Rules::Here::PowerShell)
        {
            return hereString();
        }

        if (!starts(m_at, u"<<") || at(m_at + 2) == u'<' || (m_at > 0 && m_s[m_at - 1] == u'<') || inArithmetic())
        {
            return false;
        }

        std::size_t i = m_at + 2;
        State::HereDoc doc;
        const bool shell = m_r.here == Rules::Here::Shell;

        if (at(i) == u'-' || (!shell && at(i) == u'~'))
        {
            doc.indented = true;
            ++i;
        }

        if (shell)
        {
            while (isSpace(at(i)))
            {
                ++i;
            }
        }

        const char16_t q = at(i);
        const bool quoted = q == u'"' || q == u'\'';

        if (quoted || (shell && q == u'\\'))
        {
            ++i;
        }

        const std::size_t from = i;

        while (i < m_s.size() && i - from < kMaxMark && (quoted ? m_s[i] != q : isWord(m_s[i])))
        {
            ++i;
        }

        if (i > m_s.size() || i == from)
        {
            return false;
        }

        doc.end = m_s.substr(from, i - from);

        if ((quoted && at(i) != q) || (!quoted && !bareMark(doc)))
        {
            return false;
        }

        if (m_st->pending.size() < kMaxPending)
        {
            m_st->pending.push_back(std::move(doc));
        }

        return take(i + (quoted ? 1 : 0), T::Operator, true);
    }

    // ruby's `list <<ITEM` is a here-document, `list << item` and `1 <<two` are not
    bool bareMark(const State::HereDoc& doc) const
    {
        const char16_t c = doc.end[0];
        return m_r.here == Rules::Here::Ruby && !doc.indented ? c >= u'A' && c <= u'Z' : isAlpha(c);
    }

    bool inArithmetic()
    {
        if (!m_arithmeticKnown)
        {
            m_arithmetic = m_s.find(u"((");
        }

        m_arithmeticKnown = true;
        return m_r.here == Rules::Here::Shell && m_arithmetic < m_at;
    }

    bool hereString()
    {
        const bool opens = m_at + 2 == m_s.size() && m_s[m_at] == u'@' && in(u"\"'", m_s[m_at + 1]);
        if (!opens)
        {
            return false;
        }

        const char16_t close[] = { m_s[m_at + 1], u'@' };
        openQuote({}, View(close, 2), 0, false, true, 0);
        m_st->lineStart = true;
        add(m_at, m_s.size(), T::String);
        m_at = m_s.size();
        return true;
    }

    void hereDocLine()
    {
        const State::HereDoc& doc = m_st->pending.front();
        std::size_t from = 0;

        if (doc.indented)
        {
            while (isSpace(at(from)))
            {
                ++from;
            }
        }

        std::size_t to = m_s.size();

        if (to > from && m_s[to - 1] == u'\r')
        {
            --to;
        }

        const bool ends = m_s.substr(from, to - from) == doc.end;
        add(0, m_s.size(), ends ? T::Operator : T::String);

        if (!ends)
        {
            return;
        }

        m_st->pending.erase(m_st->pending.begin());

        if (m_st->pending.empty())
        {
            m_st->in = State::In::Code;
        }
    }

    // ---- names, numbers and signs

    bool variable()
    {
        using V = Rules::Vars;
        std::size_t to = m_at;

        switch (m_r.vars)
        {
        case V::None:
            return false;
        case V::Shell:
            to = dollar(u"@*#?$!-", false);
            break;
        case V::PowerShell:
            to = m_s[m_at] == u'@' && isAlpha(at(m_at + 1)) ? name(m_at + 1, {}) : dollar(u"?$^", true);
            break;
        case V::Batch:
            to = batchVariable();
            break;
        case V::Perl:
            to = perlVariable();
            break;
        case V::Ruby:
            to = rubyVariable();
            break;
        }

        return to > m_at && take(to, T::Variable, true);
    }

    std::size_t name(std::size_t i, View extra) const
    {
        while (i < m_s.size() && (isWord(m_s[i]) || in(extra, m_s[i])))
        {
            ++i;
        }

        return i;
    }

    // $name, ${...}, $1 and the one-character ones in `special`; the current position when it is none of them
    std::size_t dollar(View special, bool scoped) const
    {
        if (m_s[m_at] != u'$' || m_at + 1 >= m_s.size())
        {
            return m_at;
        }

        const char16_t c = m_s[m_at + 1];

        if (c == u'{')
        {
            const std::size_t end = m_s.find(u'}', m_at);
            return end == View::npos ? m_s.size() : end + 1;
        }

        if (isAlpha(c))
        {
            return name(m_at + 1, scoped ? View(u":") : View());
        }

        return isDigit(c) || in(special, c) ? m_at + 2 : m_at;
    }

    std::size_t batchVariable() const
    {
        const char16_t c = m_s[m_at], n = at(m_at + 1);

        if (c != u'%' && c != u'!')
        {
            return m_at;
        }

        if (c == u'%' && (isDigit(n) || n == u'*'))
        {
            return m_at + 2;
        }

        if (c == u'%' && n == u'%')
        {
            return isWord(at(m_at + 2)) ? m_at + 3 : at(m_at + 2) == u'~' ? name(m_at + 3, {}) : m_at + 2;
        }

        if (c == u'%' && n == u'~')
        {
            return name(m_at + 2, {});
        }

        const std::size_t to = name(m_at + 1, c == u'%' ? View(u"~:=*-,().") : View());
        return to > m_at + 1 && at(to) == c ? to + 1 : m_at;
    }

    std::size_t perlVariable() const
    {
        const char16_t c = m_s[m_at], n = at(m_at + 1), n2 = at(m_at + 2);

        if (c == u'$' && n == u'#' && isAlpha(n2))
        {
            return name(m_at + 2, u":");
        }

        if (c == u'$' && n == u'#' && (n2 == u'{' || n2 == u'$'))
        {
            return m_at + 2;
        }

        if (c == u'$')
        {
            return isAlpha(n) ? name(m_at + 1, u":") : dollar(u"&`'+!@/\\,;.$<>()[]0-\"|?:^", false);
        }

        if (c == u'@')
        {
            return isAlpha(n) ? name(m_at + 1, u":") : m_at;
        }

        return c == u'%' && !m_value && isAlpha(n) ? name(m_at + 1, u":") : m_at;
    }

    std::size_t rubyVariable() const
    {
        const char16_t c = m_s[m_at];

        if (c == u'$')
        {
            return dollar(u"!@&~?:_,./;<>*$\"", false);
        }

        if (c != u'@')
        {
            return m_at;
        }

        const std::size_t from = m_at + (at(m_at + 1) == u'@' ? 2 : 1);
        return isAlpha(at(from)) ? name(from, {}) : m_at;
    }

    bool decorator()
    {
        if (!m_r.decorators || m_s[m_at] != u'@' || !onlySpaceBefore() || !isAlpha(at(m_at + 1)))
        {
            return false;
        }

        return take(name(m_at + 1, u"."), T::Name, false);
    }

    bool number()
    {
        if (!isDigit(m_s[m_at]))
        {
            return false;
        }

        std::size_t to = name(m_at, u".");

        while (to > m_at && m_s[to - 1] == u'.')
        {
            --to;
        }

        bool whole = m_s[m_at] == u'0' && (at(m_at + 1) | 32) == u'x';

        for (std::size_t i = m_at; !whole; ++i)
        {
            if (i == to)
            {
                whole = true;
            }
            else if (!isDigit(m_s[i]) && !in(u"._", m_s[i]))
            {
                break; // 3rd, 10MB
            }
        }

        if (whole)
        {
            return take(to, T::Number, true);
        }

        m_at = to;
        m_value = true;
        return true;
    }

    // PowerShell: Get-Item is a command, -eq an operator, -Name a parameter.
    bool dashWord()
    {
        if (!m_r.dashWords)
        {
            return false;
        }

        static const std::set<std::string> operators =
        {
            "eq", "ne", "gt", "lt", "ge", "le", "like", "notlike", "match", "notmatch", "contains", "notcontains", "in",
            "notin", "and", "or", "not", "xor", "is", "isnot", "as", "replace", "split", "join", "f", "band", "bor"
        };

        if (m_s[m_at] == u'-')
        {
            if (!isAlpha(at(m_at + 1)) || (m_at > 0 && isWord(m_s[m_at - 1])))
            {
                return false;
            }

            const std::size_t to = name(m_at + 1, {});
            return take(to, operators.count(ascii(m_at + 1, to, true)) ? T::Operator : T::Name, false);
        }

        if (!isAlpha(m_s[m_at]))
        {
            return false;
        }

        const std::size_t verb = name(m_at, {});
        return at(verb) == u'-' && isAlpha(at(verb + 1)) && take(name(verb + 1, {}), T::Builtin, false);
    }

    std::string ascii(std::size_t from, std::size_t to, bool lower) const
    {
        std::string out;

        for (std::size_t i = from; i < to && i - from < kMaxMark; ++i)
        {
            out += m_s[i] >= 0x80 ? '?' : char(m_s[i]);
        }

        return lower ? base::Text::lower(out) : out;
    }

    bool word()
    {
        if (!isAlpha(m_s[m_at]) && (m_s[m_at] == u'-' || !in(m_r.wordExtra, m_s[m_at])))
        {
            return false;
        }

        const std::size_t to = name(m_at, m_r.wordExtra);

        const bool member = m_at > 0 && m_s[m_at - 1] == u'.' && m_r.wordExtra.empty(); // x.then is not the keyword
        if (!member && to - m_at < kMaxMark)
        {
            const std::string w = ascii(m_at, to, m_r.ignoreCase);

            if (m_r.keywordSet.count(w))
            {
                return take(to, T::Keyword, false);
            }

            if (m_r.builtinSet.count(w))
            {
                return take(to, T::Builtin, m_r.vars != Rules::Vars::Perl); // perl: split /,/ takes a pattern
            }
        }

        m_at = to;
        m_value = true;
        return true;
    }

    bool operators()
    {
        if (!in(m_r.operators, m_s[m_at]))
        {
            return false;
        }

        const auto bracket = [](char16_t c)
        {
            return c == u'[' || c == u']';
        };

        const bool joins = !m_out.empty() && m_out.back().kind == T::Operator &&
                           std::size_t(m_out.back().offset + m_out.back().length) == m_at &&
                           bracket(m_s[m_at - 1]) == bracket(m_s[m_at]); // "]]" and "&&" are one sign, "];" two
        m_value = m_s[m_at] == u']';
        ++m_at;

        if (joins)
        {
            ++m_out.back().length;
        }
        else
        {
            m_out.push_back({ int(m_at - 1), 1, T::Operator });
        }

        return true;
    }

    static constexpr std::size_t kMaxMark = 64;   // a longer word or here-document mark is not one we know
    static constexpr std::size_t kMaxPending = 8; // here-documents opened on one line

    const Rules& m_r;
    View m_s;
    State* m_st;
    std::vector<ScriptSpan> m_out;
    std::size_t m_at = 0, m_firstWord = View::npos, m_arithmetic = View::npos;
    bool m_value = false; // the last thing read was a value, so a / divides
    bool m_noRegex = false, m_arithmeticKnown = false, m_flags = false, m_escapedEnd = false;
};

} // namespace

std::uint32_t ScriptLexState::hash() const
{
    std::uint32_t h = 2166136261u;
    const auto mix = [&h](std::uint32_t v)
    {
        h = (h ^ v) * 16777619u;
    };

    const auto text = [&](const std::u16string& s)
    {
        mix(std::uint32_t(s.size()));

        for (const char16_t c : s)
        {
            mix(c);
        }
    };

    mix(std::uint32_t(in));
    text(open);
    text(close);

    for (const std::uint32_t v :
         {
             std::uint32_t(escape), std::uint32_t(doubled), std::uint32_t(manyLines), std::uint32_t(lineStart),
             std::uint32_t(depth), std::uint32_t(parts), std::uint32_t(kind)
         })
    {
        mix(v);
    }

    for (const HereDoc& d : pending)
    {
        text(d.end);
        mix(d.indented);
    }

    return h;
}

const ScriptLexer* ScriptLexer::forInterpreter(std::string_view id)
{
    static const std::vector<ScriptLexer> lexers(rulesTable().begin(), rulesTable().end());
    for (const ScriptLexer& l : lexers)
    {
        if (std::find(l.m_rules.ids.begin(), l.m_rules.ids.end(), id) != l.m_rules.ids.end())
        {
            return &l;
        }
    }

    return nullptr;
}

std::vector<ScriptSpan> ScriptLexer::line(std::u16string_view text, ScriptLexState* state) const
{
    return Line(m_rules, text, state).read();
}

std::vector<std::vector<ScriptSpan>> ScriptLexer::script(std::u16string_view text) const
{
    std::vector<std::vector<ScriptSpan>> out;
    ScriptLexState state;
    for (std::size_t from = 0;;)
    {
        const std::size_t end = text.find(u'\n', from);
        out.push_back(line(text.substr(from, end == View::npos ? View::npos : end - from), &state));

        if (end == View::npos)
        {
            return out;
        }

        from = end + 1;
    }
}

const std::vector<std::string>& ScriptLexer::keywords() const
{
    return m_rules.keywords;
}

const std::vector<std::string>& ScriptLexer::builtins() const
{
    return m_rules.builtins;
}

} // namespace updraft::fleet
