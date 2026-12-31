// The script languages: the one table everything reads, how a language is recognised, the warnings, the syntax check
// that runs nothing, and the colouring (including hostile text at the size limit).
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/File.h"
#include "support/Log.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/Uuid.h"
#include "updraft/base/Arch.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/Script.h"
#include "updraft/script_text/ScriptLanguageDef.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptLexer.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptLint.h"
#include "updraft/script_text/ScriptSpan.h"
#include "updraft/script_text/ScriptSyntax.h"
#include "updraft/script_text/ScriptTemplate.h"
#include "updraft/script_text/ScriptToken.h"
#include "updraft/script_text/ScriptWarning.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <set>

using namespace updraft;
using namespace updraft::fleet;
using By = ScriptLanguages::Detected::By;
using T = ScriptToken;
using Kind = ScriptWarning::Kind;

namespace
{

using Pairs = std::vector<std::pair<std::string, T>>;

// The coloured parts of one line of `text`.
Pairs kinds(const std::string& id, const std::string& text, std::size_t line = 0)
{
    const std::u16string all = base::Text::toUtf16(text);
    std::size_t from = 0;

    for (std::size_t i = 0; i < line; ++i)
    {
        from = all.find(u'\n', from) + 1;
    }

    Pairs out;

    const auto lines = ScriptLexer::forInterpreter(id)->script(all);
    for (const ScriptSpan& s : lines.at(line))
    {
        out.push_back(
        {
            base::Text::fromUtf16(
                std::u16string_view(all).substr(from + std::size_t(s.offset), std::size_t(s.length))),
            s.kind
        });
    }

    return out;
}

bool has(const Pairs& p, const std::string& text, T kind)
{
    return std::ranges::find(p, std::pair(text, kind)) != p.end();
}

bool warns(const std::vector<ScriptWarning>& w, Kind k)
{
    const auto hasKind = [&](const ScriptWarning& x)
    {
        return x.kind == k;
    };

    return std::ranges::any_of(w, hasKind);
}

}

class TstScripts
{
public:
    void theTableIsConsistent()
    {
        std::set<std::string> ids;

        std::set<std::string> codes;
        for (const ScriptLanguageDef& d : ScriptLanguages::all())
        {
            REQUIRE_MESSAGE(ids.insert(d.id).second, d.id);
            REQUIRE_MESSAGE(codes.insert(d.missingCode).second, d.missingCode);

            // the server drops a result whose code has anything else in it
            REQUIRE_MESSAGE(d.missingCode.size() <= 24, d.missingCode);
            REQUIRE_MESSAGE(d.missingCode.find_first_not_of("abcdefghijklmnopqrstuvwxyz-") == std::string::npos,
                            d.missingCode);
            REQUIRE_MESSAGE(!d.extensions.empty(), d.id);
            REQUIRE_MESSAGE(!d.platforms.empty(), d.id);
            REQUIRE_MESSAGE(ScriptLexer::forInterpreter(d.id), d.id);
            REQUIRE_MESSAGE(!ScriptTemplate::of(d.id).empty(), d.id);
            REQUIRE_MESSAGE(!d.lineComment.empty(), d.id);
        }

        REQUIRE(Script::interpreters() == ScriptLanguages::ids());

        for (const char* id : { "sh", "bash", "zsh", "powershell", "pwsh", "cmd", "python3", "perl", "ruby", "node" })
        {
            REQUIRE_MESSAGE(ids.count(id), id);
        }

        REQUIRE(ScriptLanguages::find("cmd")->runsOn("windows-arm64"));
        REQUIRE(!ScriptLanguages::find("cmd")->runsOn("macos-arm64"));
        REQUIRE(ScriptLanguages::find("lua") == nullptr);
        REQUIRE(ScriptLexer::forInterpreter("lua") == nullptr);
    }

    void everyLanguageIsDetected()
    {
        const auto is = [](const char* file, const char* body, const char* id, By by)
        {
            const auto languages = ScriptLanguages::detect(file, body);

            REQUIRE_MESSAGE(languages.id == id, (std::string(file) + " / " + body + " -> " + languages.id));
            REQUIRE_MESSAGE(int(languages.by) == int(by), file);
        };

        is("a.sh", "echo", "sh", By::Extension);
        is("a.bash", "echo", "bash", By::Extension);
        is("a.zsh", "echo", "zsh", By::Extension);
        is("C:\\x\\Fix.PS1", "", "powershell", By::Extension);
        is("a.cmd", "", "cmd", By::Extension);
        is("a.BAT", "", "cmd", By::Extension);
        is("/x.y/a.py", "", "python3", By::Extension);
        is("a.pl", "", "perl", By::Extension);
        is("a.rb", "", "ruby", By::Extension);
        is("a.js", "", "node", By::Extension);
        is("a.cjs", "", "node", By::Extension);
        is("a.applescript", "", "osascript", By::Extension);
        is("a.sh", "#!/bin/bash\necho", "bash", By::Shebang); // the first line wins
        is("a", "#!/usr/bin/env python3.12\n", "python3", By::Shebang);
        is("a", "#!/usr/bin/env -S LANG=C pwsh -NoProfile\r\n", "pwsh", By::Shebang);
        is("a", "\xEF\xBB\xBF#! /usr/bin/perl -w\n", "perl", By::Shebang);
        is("a", "#!/usr/bin/ruby3.2", "ruby", By::Shebang);
        is("a", "#!/usr/bin/env nodejs", "node", By::Shebang);
        is("a", "#!/bin/zsh -f", "zsh", By::Shebang);
        is("a", "#!/bin/sh", "sh", By::Shebang);
        is("a", "#!/usr/bin/osascript", "osascript", By::Shebang);
        is("a", "#!/usr/bin/python2.7", "", By::UnknownShebang);
        is("a.sh", "#!/usr/bin/awk -f", "", By::UnknownShebang);
        is("a.mjs", "", "", By::UnknownExtension);
        is("dir.sh/a", "", "", By::Nothing);
        is(".sh", "", "", By::Nothing);
        REQUIRE(ScriptLanguages::detect("a.sh", "#!/bin/bash").reason() == "its first line names bash");
        REQUIRE(!ScriptLanguages::shebangHasOptions("#!/usr/bin/env bash"));
        REQUIRE(ScriptLanguages::shebangHasOptions("#!/bin/bash -e"));
    }

    // Fixed argument lists, looked up only in fixed folders; not found on a system the language is not for.
    void argumentListsAreFixed()
    {
        const auto args = [](const char* id)
        {
            return base::Text::join(ScriptLanguages::find(id)->before, " ");
        };

        UPDRAFT_COMPARE(args("sh"), std::string());
        UPDRAFT_COMPARE(args("bash"), std::string("--noprofile --norc"));
        UPDRAFT_COMPARE(args("zsh"), std::string("-f"));
        UPDRAFT_COMPARE(args("powershell"), std::string("-NoProfile -NonInteractive -ExecutionPolicy Bypass -File"));
        UPDRAFT_COMPARE(args("pwsh"), std::string("-NoProfile -NonInteractive -File"));
        UPDRAFT_COMPARE(args("cmd"), std::string("/d /c"));
        UPDRAFT_COMPARE(args("python3"), std::string("-I"));
        UPDRAFT_COMPARE(args("perl"), std::string("-f"));
        UPDRAFT_COMPARE(args("ruby"), std::string("--disable=rubyopt"));
        UPDRAFT_COMPARE(args("node"), std::string());
        UPDRAFT_COMPARE(args("osascript"), std::string());
        REQUIRE(ScriptLanguages::commandLine("cmd", "f", "macos").empty());
        REQUIRE(ScriptLanguages::commandLine("osascript", "f", "linux").empty());
        REQUIRE(ScriptLanguages::commandLine("lua", "f", "macos").empty());

#ifndef _WIN32
        const auto line = ScriptLanguages::commandLine("sh", "/tmp/a b.sh", "macos");

        REQUIRE(line.size() == 2);
        UPDRAFT_COMPARE(line[1], std::string("/tmp/a b.sh")); // one argument, whatever is in it

        // the Windows folders, with a stand-in for %ProgramFiles%: the newest Python, and nothing outside the listed
        // places
        ::updraft::test::TempDir programs;

        const auto put = [&](const std::string& rel)
        {
            const std::string file = programs.path() + "/" + rel;

            REQUIRE(base::Fs::makeDirs(file.substr(0, file.rfind('/'))));
            REQUIRE(base::Fs::writeFileAtomic(file, "x"));
            std::filesystem::permissions(file, std::filesystem::perms::owner_all);
        };

        for (const char* f :
        {
            "Python39/python.exe", "Python313/python.exe", "Python312/python.exe", "nodejs/node.exe",
            "PowerShell/7/pwsh.exe", "Strawberry/perl.exe"
        })
        {
            put(f);
        }

        const char* before = std::getenv("ProgramFiles");
        const std::string keep = before ? before : "";

        setenv("ProgramFiles", programs.path().c_str(), 1);

        const std::string python = ScriptLanguages::locate("python3", "windows");
        const std::string node = ScriptLanguages::locate("node", "windows");
        const std::string pwsh = ScriptLanguages::locate("pwsh", "windows");
        const std::string perl = ScriptLanguages::locate("perl", "windows");

        if (before)
        {
            setenv("ProgramFiles", keep.c_str(), 1);
        }
        else
        {
            unsetenv("ProgramFiles");
        }

        UPDRAFT_COMPARE(python, programs.path() + "/Python313/python.exe");
        UPDRAFT_COMPARE(node, programs.path() + "/nodejs/node.exe");
        UPDRAFT_COMPARE(pwsh, programs.path() + "/PowerShell/7/pwsh.exe");
        UPDRAFT_COMPARE(perl, std::string());
#endif
    }

    void onlyPowerShellGetsAByteOrderMark()
    {
        const std::string body = "x\r\n\xC2\xA0y";
        for (const ScriptLanguageDef& d : ScriptLanguages::all())
        {
            UPDRAFT_COMPARE(ScriptLanguages::fileBytes(d.id, body),
                            (d.id == "powershell" || d.id == "pwsh" ? "\xEF\xBB\xBF" : "") + body);
        }

        UPDRAFT_COMPARE(ScriptLanguages::fileBytes("pwsh", "\xEF\xBB\xBFx"), std::string("\xEF\xBB\xBFx")); // never two
    }

    // perl runs the program a #! line names when that is not perl, so such a command is refused by everyone who parses
    // it.
    void perlNeverHandsAScriptToAnotherProgram()
    {
        CommandTarget all;
        all.all = true;
        Script script;
        script.interpreter = "perl";
        script.body = "#!/bin/sh\necho hi\n";
        const auto now = base::Time::now();

        REQUIRE(base::Text::contains(CommandBuilder::buildScript(script, all, now, 0).error, "must name perl"));
        script.interpreter = "ruby";
        REQUIRE(base::Text::contains(CommandBuilder::buildScript(script, all, now, 0).error, "must name ruby"));
        script.interpreter = "bash";
        REQUIRE(CommandBuilder::buildScript(script, all, now, 0).command);
        script.interpreter = "perl";

        for (const char* body : { "#!/usr/bin/perl -w\nprint 1;", "#!/usr/bin/env perl\n", "print 1;", "# !/bin/sh\n" })
        {
            script.body = body;
            REQUIRE_MESSAGE(CommandBuilder::buildScript(script, all, now, 0).command, body);
        }

        // too much for one command even though the body is within its own limit: the reason names the script
        script.body = std::string(Script::kMaxBody, '"');
        REQUIRE(base::Text::contains(CommandBuilder::buildScript(script, all, now, 0).error, "Shorten the script"));
    }

    void warningsNameLikelyMistakes()
    {
        const auto check = [](const char* id, const std::string& body, std::vector<std::string> on = {})
        {
            return ScriptLint::check(id, body, on);
        };

        REQUIRE(warns(check("bash", "echo a\r\necho b\r\n"), Kind::LineEndings));
        REQUIRE(!warns(check("python3", "print(1)\r\n"), Kind::LineEndings));
        REQUIRE(warns(check("cmd", "@echo off\necho x\n"), Kind::LineEndings));
        REQUIRE(!warns(check("cmd", "@echo off\r\necho x\r\n"), Kind::LineEndings));
        REQUIRE(warns(check("bash", "#!/bin/zsh\n"), Kind::Shebang));
        REQUIRE(warns(check("perl", "#!/bin/sh\n"), Kind::Shebang));
        REQUIRE(warns(check("bash", "#!/bin/bash -e\n"), Kind::Shebang));
        REQUIRE(!warns(check("bash", "#!/bin/bash\n"), Kind::Shebang));

        const auto zsh = check("zsh", "echo\n", { "windows-x64", "macos-arm64" });

        REQUIRE(zsh.size() == 1);
        REQUIRE(base::Text::contains(zsh[0].text, "Windows"));
        REQUIRE(warns(check("sh", "echo\xC2\xA0hi\n"), Kind::Hidden));
        REQUIRE(warns(check("sh", "a\nif x \xE2\x80\xAE then\n"), Kind::Hidden));
        UPDRAFT_COMPARE(check("sh", "a\nb \xE2\x80\x8B\n").at(0).line, 2);
        REQUIRE(warns(check("node", "import fs from 'fs'\n"), Kind::Module));

        for (const char* line :
        {
            "password=hunter22", "export API_TOKEN='abcdef123456'", "{\"secret\": \"abcdefgh\"}",
            "x --password hunter22 y", "curl -H ghp_0123456789abcdefghijklmnopqrstuvwxyz",
            "-----BEGIN OPENSSH PRIVATE KEY-----", "key=AKIAABCDEFGHIJKLMNOP"
        })
        {
            REQUIRE_MESSAGE(ScriptLint::looksSecret(line), line);
        }

        for (const char* line :
             {
                 "password=$1", "password=<yours>", "read -s password", "echo \"enter the password: \"", "token=",
                 "tokenize(x)", "task-1234", "secret=\"$(cat f)\""
             })
        {
            REQUIRE_MESSAGE(!ScriptLint::looksSecret(line), line);
        }

        const auto checked = check("sh", "password=hunter22\n");

        REQUIRE(!base::Text::contains(checked.at(0).text, "hunter22")); // the warning does not repeat it

        for (const ScriptTemplate& t : ScriptTemplate::all())
        {
            REQUIRE_MESSAGE(ScriptLint::check(t.interpreter, t.body).empty(), (t.interpreter + ": " + t.name));
        }
    }

    // The syntax check runs nothing: scripts that would leave a file behind, even from BEGIN blocks, leave none.
    void theSyntaxCheckRunsNothing()
    {
        ::updraft::test::TempDir dir;
        const std::string mark = dir.path() + "/ran";

        const std::vector<std::array<std::string, 3>> scripts =
        {
            { "sh", "touch '" + mark + "'\n", "if true; then\n" },
            { "bash", "x=$(touch '" + mark + "')\n", "for x in 1; do\n" },
            { "zsh", "touch '" + mark + "'\n", "if true; then\n" },
            { "python3", "open('" + mark + "','w').close()\n", "def f(:\n" },
            { "ruby", "BEGIN { File.write('" + mark + "', '') }\n", "def f(\n" },
            { "node", "require('fs').writeFileSync('" + mark + "', '')\n", "function (\n" },
            { "pwsh", "New-Item -Path '" + mark + "' -ItemType File\n", "if ($x {\n" },
        };

        int checked = 0;

        for (const auto& [id, good, bad] : scripts)
        {
            const auto ok = ScriptSyntax::check(id, good);

            REQUIRE_MESSAGE(!base::Fs::existsAny(mark), id);

            if (ok.state == ScriptSyntax::State::NotChecked)
            {
                REQUIRE_MESSAGE(base::Text::contains(ok.text, "not installed"), (id + ": " + ok.text));
                continue;
            }

            ++checked;
            REQUIRE_MESSAGE(ok.state == ScriptSyntax::State::Ok, (id + ": " + ok.text));

            const auto problem = ScriptSyntax::check(id, bad);

            REQUIRE_MESSAGE(problem.state == ScriptSyntax::State::Problems, id);
            REQUIRE_MESSAGE(!problem.text.empty(), id);
        }

        MESSAGE("syntax modes checked with installed interpreters: " << checked);

        for (const char* id : { "perl", "cmd", "osascript" })
        {
            REQUIRE_MESSAGE(!ScriptSyntax::hasMode(id), id);
            REQUIRE_MESSAGE(ScriptSyntax::check(id, "x").state == ScriptSyntax::State::NotChecked, id);
        }

        REQUIRE(ScriptSyntax::check("pwsh", "using module Evil\n").state == ScriptSyntax::State::NotChecked);
        REQUIRE(ScriptSyntax::check("pwsh", "Configuration X { }\n").state == ScriptSyntax::State::NotChecked);

        for (const ScriptTemplate& t : ScriptTemplate::all())
        {
            const auto otherChecked = ScriptSyntax::check(t.interpreter, t.body);

            REQUIRE_MESSAGE(otherChecked.state != ScriptSyntax::State::Problems,
                            (t.interpreter + " " + t.name + ": " + otherChecked.text));
        }
    }

    void coloursEachLanguage()
    {
        UPDRAFT_COMPARE(kinds("sh", "echo \"a # b\" # real").at(2),
                        (std::pair<std::string, T>{ "# real", T::Comment }));
        UPDRAFT_COMPARE(kinds("sh", "n=${#list[@]} x=$1").at(0), (std::pair<std::string, T>{ "=", T::Operator }));
        REQUIRE(has(kinds("bash", "if [ -f x ]; then"), "if", T::Keyword));
        REQUIRE(kinds("bash", "/opt/if/x foo-done").empty()); // not keywords inside a word
        REQUIRE(has(kinds("powershell", "if ($x -EQ 'a''b') { Get-Item -Path 3 }"), "'a''b'", T::String));

        const auto ps = kinds("pwsh", "if ($x -eq 1) { Get-Item -Path $env:TEMP }");

        REQUIRE(has(ps, "-eq", T::Operator));
        REQUIRE(has(ps, "-Path", T::Name));
        REQUIRE(has(ps, "Get-Item", T::Builtin));
        REQUIRE(has(ps, "$env:TEMP", T::Variable));
        UPDRAFT_COMPARE(kinds("cmd", "REM nothing here").at(0),
                        (std::pair<std::string, T>{ "REM nothing here", T::Comment }));
        UPDRAFT_COMPARE(kinds("cmd", ":done").at(0), (std::pair<std::string, T>{ ":done", T::Name }));
        REQUIRE(has(kinds("cmd", "for %%i in (%PATH:;= %) do echo !x!"), "%%i", T::Variable));
        REQUIRE(has(kinds("cmd", "IF EXIST \"%~dp0a\" GOTO x"), "IF", T::Keyword));
        REQUIRE(has(kinds("python3", "@staticmethod"), "@staticmethod", T::Name));
        REQUIRE(has(kinds("python3", "def f(x): return 0x1F  # n"), "0x1F", T::Number));

        const auto perl = kinds("perl", "my @a = map { s/a#b/c/r } split /,#/, $h{x}; # end");

        REQUIRE(has(perl, "s/a#b/c/r", T::String));
        REQUIRE(has(perl, "/,#/", T::String));
        REQUIRE(has(perl, "@a", T::Variable));
        REQUIRE(has(perl, "# end", T::Comment));
        REQUIRE(has(kinds("perl", "tr{a}{b}; qw(a b) x 3"), "tr{a}{b}", T::String));
        REQUIRE(has(kinds("perl", "$x = $a / $b; # half / whole"), "# half / whole", T::Comment));
        REQUIRE(has(kinds("ruby", "%w[a b].each { |x| puts @name, $1 }"), "%w[a b]", T::String));
        REQUIRE(has(kinds("ruby", "x = y / 2 # /"), "# /", T::Comment));
        REQUIRE(has(kinds("node", "const r = /[/]x/g; // y"), "/[/]x/g", T::String));
        REQUIRE(!has(kinds("node", "p.catch(1)"), "catch", T::Keyword)); // a method, not the keyword
        REQUIRE(has(kinds("osascript", "tell application \"Finder\" -- x"), "-- x", T::Comment));
    }

    void colouringCarriesOverLines()
    {
        const std::string sh = "cat <<-EOF; cat <<'B'\nif $x\n\tEOF\nmore\nB\nif";

        REQUIRE(kinds("sh", sh, 1) == Pairs{ { "if $x", T::String } });
        REQUIRE(kinds("sh", sh, 2) == Pairs{ { "\tEOF", T::Operator } });
        REQUIRE(kinds("sh", sh, 3) == Pairs{ { "more", T::String } });
        REQUIRE(kinds("sh", sh, 5) == Pairs{ { "if", T::Keyword } });
        REQUIRE(kinds("bash", "echo $((1 << two))\nif", 1) ==
                Pairs{ { "if", T::Keyword } }); // a shift, not a here-document
        REQUIRE(kinds("bash", "cat <<< word\nif", 1) == Pairs{ { "if", T::Keyword } });
        REQUIRE(kinds("sh", "x='a\nif\n' ; fi", 1) == Pairs{ { "if", T::String } });
        REQUIRE(has(kinds("sh", "x='a\nif\n' ; fi", 2), "fi", T::Keyword));
        REQUIRE(kinds("powershell", "<# one\nstill #> if", 1) ==
                Pairs{ { "still #>", T::Comment }, { "if", T::Keyword } });
        REQUIRE(kinds("powershell", "$x = @\"\nif \"@ no\n\"@; if", 1) == Pairs{ { "if \"@ no", T::String } });
        REQUIRE(has(kinds("powershell", "$x = @\"\nif\n\"@; if", 2), "if", T::Keyword));
        REQUIRE(kinds("python3", "'''a\nif '''; if", 1) == Pairs{ { "if '''", T::String }, { "if", T::Keyword } });
        REQUIRE(kinds("python3", "x = 'open\nif", 1) ==
                Pairs{ { "if", T::Keyword } }); // a one-line string ends with its line
        REQUIRE(kinds("python3", "x = 'open\\\nif' if", 1) == Pairs{ { "if'", T::String }, { "if", T::Keyword } });
        REQUIRE(kinds("perl", "=head1 X\nif\n=cut\nif", 1) == Pairs{ { "if", T::Comment } });
        REQUIRE(kinds("perl", "=head1 X\nif\n=cut\nif", 3) == Pairs{ { "if", T::Keyword } });
        REQUIRE(kinds("perl", "print <<\"E\" . 'x';\nif\nE\nif", 1) == Pairs{ { "if", T::String } });
        REQUIRE(kinds("perl", "print <<\"E\" . 'x';\nif\nE\nif", 3) == Pairs{ { "if", T::Keyword } });
        REQUIRE(kinds("perl", "s{a{1}\n if}{b\n} ; if", 2) == Pairs{ { "}", T::String }, { "if", T::Keyword } });
        REQUIRE(kinds("perl", "__END__\nif", 1) == Pairs{ { "if", T::Comment } });
        REQUIRE(kinds("ruby", "=begin\nif\n=end\nif", 1) == Pairs{ { "if", T::Comment } });
        REQUIRE(kinds("ruby", "x = <<~SQL\n if\n SQL\nif", 1) == Pairs{ { " if", T::String } });
        REQUIRE(kinds("ruby", "list << item\nif", 1) == Pairs{ { "if", T::Keyword } });
        REQUIRE(kinds("node", "`a\nif` if", 1) == Pairs{ { "if`", T::String }, { "if", T::Keyword } });
        REQUIRE(kinds("node", "/* a\nif */ if", 1) == Pairs{ { "if */", T::Comment }, { "if", T::Keyword } });
        REQUIRE(kinds("osascript", "(* a (* b *)\n *) if", 1) == Pairs{ { " *)", T::Comment }, { "if", T::Keyword } });

        // another end mark is another state, so an editor knows the lines below changed
        ScriptLexState state;
        ScriptLexState scriptLexState;

        ScriptLexer::forInterpreter("sh")->line(u"cat <<EOF", &state);
        ScriptLexer::forInterpreter("sh")->line(u"cat <<END", &scriptLexState);
        REQUIRE(!(state == scriptLexState));
        REQUIRE(state.hash() != scriptLexState.hash());
    }

    // Text made to be slow for a colouring that looks ahead: one long line at the size limit, in every language.
    void hostileTextStaysQuick()
    {
        const char* const pieces[] =
        {
            "/",
            "/[",
            "<<\"",
            "<<",
            "${",
            "$",
            "\"",
            "'",
            "%",
            "!",
            "%%",
            "`",
            "\\",
            "((",
            "s{",
            "q(",
            "(*",
            "/*",
            "<#",
            "@\"",
            " ",
            "a",
            "-",
            "=",
            "%w[",
            "y/ ",
            "<<A ",
            "$(",
            "#",
            "'''",
            "\xF0\x9F\x98\x80",
            "0",
            "a-",
            "-a",
            "@",
            "$#"
        };

        const auto begin = std::chrono::steady_clock::now();

        for (const std::string& id : ScriptLanguages::ids())
        {
            for (const char* p : pieces)
            {
                std::string text;

                while (text.size() < Script::kMaxBody)
                {
                    text += p;
                }

                const auto lines = ScriptLexer::forInterpreter(id)->script(base::Text::toUtf16(text));

                REQUIRE(lines.size() == 1);
            }
        }

        const auto ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();

        REQUIRE_MESSAGE(ms < 20000, ms); // about 400 texts of 48 KiB each
    }

    void theDocumentedTableIsTheRealOne()
    {
        ::updraft::test::File f(std::string(CONSOLE_DOC_PATH));

        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        REQUIRE_MESSAGE(
            base::Text::contains(std::string(f.readAll()), ScriptLanguages::markdown()),
            "docs/fleet-console.md is out of date: paste the output of `updraftctl fleet scripts languages`");
    }
};

UPDRAFT_CASE(TstScripts, theTableIsConsistent)
UPDRAFT_CASE(TstScripts, everyLanguageIsDetected)
UPDRAFT_CASE(TstScripts, argumentListsAreFixed)
UPDRAFT_CASE(TstScripts, onlyPowerShellGetsAByteOrderMark)
UPDRAFT_CASE(TstScripts, perlNeverHandsAScriptToAnotherProgram)
UPDRAFT_CASE(TstScripts, warningsNameLikelyMistakes)
UPDRAFT_CASE(TstScripts, theSyntaxCheckRunsNothing)
UPDRAFT_CASE(TstScripts, coloursEachLanguage)
UPDRAFT_CASE(TstScripts, colouringCarriesOverLines)
UPDRAFT_CASE(TstScripts, hostileTextStaysQuick)
UPDRAFT_CASE(TstScripts, theDocumentedTableIsTheRealOne)
