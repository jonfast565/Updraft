#include "updraft/script_text/ScriptLexer.h"

#include "Line.h"
#include "ScriptLexerRules.h"
#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptSpan.h"
#include "updraft/script_text/ScriptToken.h"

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
    Rules rules;
    rules.ids = { "sh", "bash", "zsh" };
    rules.keywords = list(
        "if then else elif fi for while until do done case esac in function select return exit break continue local export readonly declare "
        "typeset set unset shift trap source");
    rules.builtins = list(
        "echo printf cd test read eval exec cat grep sed awk curl wget rm mv cp mkdir rmdir chmod chown sudo systemctl launchctl brew apt apt-get "
        "dnf yum tar uname df du ps kill ls touch find xargs date sleep which command tee head tail sort uniq cut tr wc ln id hostname defaults "
        "softwareupdate pkill mktemp basename dirname getopts wait pwd true false");
    rules.comments = { u"#" };
    rules.commentStartsWord = true;

    rules.quotes =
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

    rules.vars = Rules::Vars::Shell;
    rules.here = Rules::Here::Shell;
    rules.operators = u"[]&|;<>=!";
    rules.wordExtra = u"-./+~";
    rules.escape = u'\\';
    return rules;
}

Rules ScriptLexer::powerShellRules()
{
    Rules rules;
    rules.ids = { "powershell", "pwsh" };
    rules.keywords = list(
        "if elseif else foreach for while do until switch function filter param begin process end try catch finally throw return exit break continue "
        "trap in class enum using data default");
    rules.ignoreCase = true;
    rules.comments = { u"#" };

    rules.quotes =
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

    rules.blocks =
    {
        {
            u"<#",
            u"#>",
            false,
            false,
            T::Comment
        }
    };

    rules.vars = Rules::Vars::PowerShell;
    rules.here = Rules::Here::PowerShell;
    rules.operators = u"|;&<>=!";
    rules.escape = u'`';
    rules.dashWords = true;
    return rules;
}

Rules ScriptLexer::batchRules()
{
    Rules rules;
    rules.ids = { "cmd" };
    rules.keywords = list(
        "if else for in do goto call exit setlocal endlocal enabledelayedexpansion enableextensions not exist defined errorlevel equ neq lss leq gtr geq");
    rules.builtins = list(
        "echo set copy move del dir mkdir md rmdir rd type cd cls pause start title ver xcopy robocopy reg net sc taskkill tasklist findstr find where "
        "powershell msiexec shutdown ping ipconfig wmic schtasks timeout icacls attrib ren pushd popd");
    rules.ignoreCase = true;

    rules.quotes =
    {
        {
            u"\"",
            u"\"",
            0,
            false,
            false
        }
    };

    rules.vars = Rules::Vars::Batch;
    rules.operators = u"&|<>=";
    rules.escape = u'^';
    rules.batchLines = true;
    return rules;
}

Rules ScriptLexer::pythonRules()
{
    Rules rules;
    rules.ids = { "python3" };
    rules.keywords = list(
        "and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass "
        "raise return try while with yield None True False");
    rules.builtins = list(
        "print len range open str int float list dict set tuple bool bytes isinstance enumerate zip sorted sum min max any all map filter input type "
        "repr super getattr setattr hasattr abs round reversed iter next");
    rules.comments = { u"#" };

    rules.quotes =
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

    rules.operators = u"+-*/%=<>!&|^~";
    rules.decorators = true;
    return rules;
}

Rules ScriptLexer::perlRules()
{
    Rules rules;
    rules.ids = { "perl" };
    rules.keywords = list(
        "if elsif else unless while until for foreach do last next redo return sub my our local use no package require and or not xor eq ne lt gt le ge "
        "cmp x BEGIN END given when default state");
    rules.builtins = list(
        "print printf say open close die warn push pop shift unshift splice split join keys values each exists delete defined undef ref bless scalar "
        "chomp chop lc uc lcfirst ucfirst length substr index rindex sprintf sort reverse grep map system exec exit eval unlink rename mkdir rmdir "
        "opendir readdir closedir stat chdir chmod chown time localtime gmtime sleep wantarray binmode eof read seek select kill wait");
    rules.comments = { u"#" };

    rules.quotes =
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

    rules.blocks =
    {
        {
            u"=",
            u"=cut",
            true,
            false,
            T::Comment
        }
    };

    rules.endMarks = { u"__END__", u"__DATA__" };
    rules.vars = Rules::Vars::Perl;
    rules.here = Rules::Here::Perl;
    rules.operators = u"+-*/%=<>!&|^~.?:";
    rules.quoteWords = { u"q", u"qq", u"qw", u"qr", u"qx", u"m", u"s", u"tr", u"y" };
    rules.regexes = true;
    return rules;
}

Rules ScriptLexer::rubyRules()
{
    Rules rules;
    rules.ids = { "ruby" };
    rules.keywords = list(
        "alias and begin BEGIN break case class def do else elsif end END ensure false for if in module next nil not or redo rescue retry return self "
        "super then true undef unless until when while yield");
    rules.builtins = list(
        "puts print p require require_relative raise loop lambda proc attr_reader attr_writer attr_accessor include extend format printf gets sleep "
        "system exec exit abort warn catch throw rand freeze File Dir IO ENV ARGV Hash Array String Integer Float Time");
    rules.comments = { u"#" };

    rules.quotes =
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

    rules.blocks =
    {
        {
            u"=begin",
            u"=end",
            true,
            false,
            T::Comment
        }
    };

    rules.endMarks = { u"__END__" };
    rules.vars = Rules::Vars::Ruby;
    rules.here = Rules::Here::Ruby;
    rules.operators = u"+-*/%=<>!&|^~?:";
    rules.regexes = true;
    rules.percentQuotes = true;
    return rules;
}

Rules ScriptLexer::nodeRules()
{
    Rules rules;
    rules.ids = { "node" };
    rules.keywords = list(
        "async await break case catch class const continue debugger default delete do else export extends finally for function if import in instanceof "
        "let new of return static super switch this throw try typeof var void while with yield null true false undefined");
    rules.builtins = list(
        "console require module exports process Buffer JSON Math Object Array String Number Boolean Date Map Set Promise RegExp Error Symbol parseInt "
        "parseFloat setTimeout setInterval setImmediate clearTimeout clearInterval fetch __dirname __filename globalThis");
    rules.comments = { u"//", u"#!" };

    rules.quotes =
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

    rules.blocks =
    {
        {
            u"/*",
            u"*/",
            false,
            false,
            T::Comment
        }
    };

    rules.operators = u"+-*/%=<>!&|^~?:";
    rules.regexes = true;
    return rules;
}

Rules ScriptLexer::appleScriptRules()
{
    Rules rules;
    rules.ids = { "osascript" };
    rules.keywords = list(
        "on end tell to of the if then else repeat with from while until times in set get copy return try error exit my its it as is and or not global "
        "local property script considering ignoring timeout transaction given where whose every some first last contains equal greater less than "
        "starts ends");
    rules.builtins = list(
        "do shell display dialog alert notification activate quit delay log open close make new delete count run launch round random current date path "
        "POSIX file alias application text item items true false missing value result tab quoted form");
    rules.ignoreCase = true;
    rules.comments = { u"--", u"#" };

    rules.quotes =
    {
        {
            u"\"",
            u"\"",
            u'\\',
            false,
            true
        }
    };

    rules.blocks =
    {
        {
            u"(*",
            u"*)",
            false,
            true,
            T::Comment
        }
    };

    rules.operators = u"+-*/=<>&^";
    return rules;
}

const std::vector<Rules>& ScriptLexer::rulesTable()
{
    static const std::vector<Rules> table = []
    {
        std::vector<Rules> rules
        {
            shellRules(), powerShellRules(), batchRules(), pythonRules(), perlRules(), rubyRules(), nodeRules(),
            appleScriptRules()
        };

        for (Rules& r : rules)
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

        return rules;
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
