#include "updraft/fleet/ScriptLexer.h"

#include "Line.h"
#include "ScriptLexerRules.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLexState.h"
#include "updraft/fleet/ScriptSpan.h"
#include "updraft/fleet/ScriptToken.h"

#include <algorithm>

namespace updraft::fleet
{

using T = ScriptToken;
using View = std::u16string_view;

namespace
{

using Rules = ScriptLexer::Rules;

}

std::vector<std::string> ScriptLexer::list(const char* words)
{
    std::vector<std::string> out = base::Text::split(words, ' ');
    out.erase(std::remove(out.begin(), out.end(), std::string()), out.end());
    std::sort(out.begin(), out.end());
    return out;
}

// the languages: edit a table to change what is coloured
Rules ScriptLexer::shellRules()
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

Rules ScriptLexer::powerShellRules()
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

Rules ScriptLexer::batchRules()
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

Rules ScriptLexer::pythonRules()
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

Rules ScriptLexer::perlRules()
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

Rules ScriptLexer::rubyRules()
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

Rules ScriptLexer::nodeRules()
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

Rules ScriptLexer::appleScriptRules()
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

const std::vector<Rules>& ScriptLexer::rulesTable()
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
