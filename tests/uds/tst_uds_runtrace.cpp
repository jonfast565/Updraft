// The runtime's observable behaviour, recorded once and replayed: every compiled program of the compile corpus that
// stays inside a sandbox is installed and uninstalled there, and what the run reports (trace events, details, message
// boxes, the result) and leaves on disk must match tests/uds/runtrace.jsonl.zst. It pins the interpreter while its
// internals move from Qt to std C++.
// To refresh (only when a change of behaviour is intended): UPDRAFT_UDS_RUNTRACE_RECORD=1 tst_uds_runtrace record
#include "CorpusSupport.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"
#include "updraft/uds/Interpreter.h"

#include "Test.h"

#include <filesystem>
#include <set>
#include "ContainerOps.h"
#include "Files.h"
#include "TextOps.h"
#include "Utility.h"
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft;
using namespace updraft::test::corpus;
using base::Json;

namespace
{

const std::string kTraces = std::string(UDS_RUNTRACE_FILE);

// Writes everything a run tells its host as text lines.
class RecordingHost : public uds::Host
{
public:
    std::vector<std::string> lines;

    bool wantsTrace() const override { return true; }

    void trace(const uds::TraceEvent& e) override
    {
        const auto q = [](const std::string& s)
        {
            return s;
        };

        std::vector<std::string> changed;

        for (const auto& [k, v] : e.changed)
        {
            ::updraft::test::ListOps::append(changed, { q(k) + '=' + q(v) });
        }

        std::vector<std::string> vars;

        for (const auto& [k, v] : e.vars)
        {
            ::updraft::test::ListOps::append(vars, { q(k) + '=' + q(v) });
        }

        std::vector<std::string> args;

        for (const std::string& a : e.args)
        {
            ::updraft::test::ListOps::append(args, { q(a) });
        }

        ::updraft::test::ListOps::append(
            lines,
            {
                ::updraft::test::TextOps::args(
                  ::updraft::test::TextOps::args(
                      std::string("T %1:%2 %3 %4 [%5] ok=%6 dry=%7 rows=%8..%9 err=%10 changed=[%11] vars=[%12]"),
                      {
                          q(e.file), std::to_string(e.line), q(e.kind), q(e.op),
                          ::updraft::base::Text::join(args, std::string(1, '|')), std::to_string(e.ok),
                          std::to_string(e.dryRun), std::to_string(e.journalRowsBefore),
                          std::to_string(e.journalRowsAfter)
                      }),
                  {
                      q(e.error), ::updraft::base::Text::join(changed, std::string(1, '|')),
                      ::updraft::base::Text::join(vars, std::string(1, '|'))
                  })
            });
    }

    void detail(const std::string& line) override { ::updraft::test::ListOps::append(lines, { "D " + line }); }

    void progress(int i, int n, const std::string& d) override
    {
        ::updraft::test::ListOps::append(
            lines,
            {
                ::updraft::base::Text::qtArg(
                  ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("P %1/%2 %3"), std::to_string(i)),
                                               std::to_string(n)),
                  d)
            });
    }

    std::string messageBox(const std::string& type, const std::string& text, const std::string& sd) override
    {
        ::updraft::test::ListOps::append(lines, { "M " + type + ' ' + text + ' ' + sd });
        return sd;
    }
};

// Which programs can run here without reaching outside the sandbox or depending on this machine.
class Eligible
{
public:
    static bool program(const uds::Program& p)
    {
        for (const uds::RequirementIR& r : p.requirements)
        {
            if (r.kind != "check")
            {
                return false; // os, disk space, runtimes and commands read the machine
            }
        }

        for (const uds::SectionIR& s : p.sections)
        {
            if (!code(s.code))
            {
                return false;
            }
        }

        for (const uds::Function& f : p.functions)
        {
            if (!code(f.code))
            {
                return false;
            }
        }

        return true;
    }

private:
    static bool code(const std::vector<uds::Instr>& c)
    {
        // processes, services, the firewall, scheduled tasks, the clock and facts about this machine
        static const std::set<std::string> outside =
        {
            "Exec", "ExecWait", "ExecCapture", "ServiceInstall", "ServiceRemove", "ServiceStart", "ServiceStop",
            "FirewallAllow", "FirewallRemove", "ScheduledTask", "ScheduledTaskRemove", "Sleep", "ReadEnvStr",
            "CheckDiskSpace", "OSVersion", "IsUserAdmin"
        };

        for (const uds::Instr& in : c)
        {
            if (outside.count(in.op))
            {
                return false;
            }

            for (const std::string& a : in.args)
            {
                if (!insideText(a))
                {
                    return false;
                }
            }

            for (const auto& [k, vs] : in.flags)
            {
                for (const std::string& v : vs)
                {
                    if (!insideText(v))
                    {
                        return false;
                    }
                }
            }

            if (!insideText(in.data.dump()))
            {
                return false;
            }
        }

        return true;
    }

    // Text that cannot name a place outside the sandbox: no absolute path, drive, home or parent folder.
    static bool insideText(const std::string& s)
    {
        if (s.starts_with('/') || s.starts_with('~') || s.starts_with('\\'))
        {
            return false;
        }

        for (const char* bad : { "..", ":\\", ":/", "\"/", "|/", " /", "=/" })
        {
            if (s.find(bad) != std::string::npos)
            {
                return false;
            }
        }

        return true;
    }
};

// Folders replaced by tokens, longest first.
class Tokens
{
public:
    void add(const std::string& from, const std::string& to)
    {
        if (from.empty())
        {
            return;
        }

        // as written, canonical, and in Windows form (also escaped inside JSON)
        for (const std::string& p : { from, ::updraft::test::FileInfo(from).canonicalFilePath() })
        {
            if (p.empty())
            {
                continue;
            }

            m_map.emplace_back(p, to);
            m_map.emplace_back(
                ::updraft::base::Text::replaceAll(std::string(p), std::string(1, '/'), std::string(1, '\\')), to);
            m_map.emplace_back(::updraft::base::Text::replaceAll(std::string(p), std::string("/"), std::string("\\\\")),
                               to);
        }

        std::sort(m_map.begin(), m_map.end(),
                  [](const auto& a, const auto& b)
                  {
                      return a.first.size() > b.first.size();
                  });
    }

    std::string apply(std::string s) const
    {
        for (const auto& [from, to] : m_map)
        {
            s = ::updraft::base::Text::replaceAll(s, from, to);
        }

        return s;
    }

private:
    std::vector<std::pair<std::string, std::string>> m_map;
};

// What a folder holds: type, permission bits, link target and a hash of each file (folder names tokenised inside).
// Snapshot lines name files in NFC: Qt created names in NFD on macOS and std::filesystem keeps the script's form, and
// the file system, not the installer, decides which one a lookup matches.
// Windows has no permission bits (a folder reports 777, a file 666 or 777): there the mode is left out of both sides.
bool isSnapshotLine(const std::string& l)
{
    return l.starts_with("d ") || l.starts_with("f ") || l.starts_with("L ");
}

std::string withoutMode(std::string l)
{
#ifdef _WIN32
    if (l.starts_with("d "))
    {
        return l.substr(0, l.rfind(' ')) + " -";
    }

    if (l.starts_with("f "))
    {
        const std::size_t hash = l.rfind(' '), mode = l.rfind(' ', hash - 1);
        return l.substr(0, mode) + " -" + l.substr(hash);
    }
#endif

    return l;
}

std::string snapshotForm(const std::string& l)
{
    return isSnapshotLine(l) ? withoutMode(::updraft::base::Text::nfc(l)) : l;
}

std::vector<std::string> snapshot(const std::string& root, const Tokens& t)
{
    namespace fs = std::filesystem;
    std::vector<std::string> out;

    std::error_code ec;
    const fs::path top = base::Fs::path(root);
    for (auto it = fs::recursive_directory_iterator(top, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        const fs::path p = it->path();
        const std::string rel = ::updraft::base::Text::nfc(base::Fs::utf8(p.lexically_relative(top)));
        const fs::file_status st = fs::symlink_status(p, ec);
        const int mode = int(st.permissions()) & 07777;
        if (fs::is_symlink(st))
        {
            ::updraft::test::ListOps::append(
                out, { "L " + rel + " -> " + t.apply(base::Fs::utf8(fs::read_symlink(p, ec))) });
        }
        else if (fs::is_directory(st))
        {
            ::updraft::test::ListOps::append(
                out,
                {
                    ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("d %1 %2"), rel),
                                                 ::updraft::test::TextOps::formatNumber(mode, 0, 8))
                });
        }
        else
        {
            const auto data = base::Fs::readFile(base::Fs::utf8(p), 64 << 20);
            // through UTF-16 and back, as the recording did (via QString): invalid UTF-8 in binary files becomes U+FFFD
            const std::string text = t.apply(
                ::updraft::base::Text::fromUtf16(::updraft::base::Text::toUtf16(data.value_or("<unreadable>"))));
            ::updraft::test::ListOps::append(
                out,
                {
                    ::updraft::base::Text::qtArg(
                      ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("f %1 %2 %3"), rel),
                                                   ::updraft::test::TextOps::formatNumber(mode, 0, 8)),
                      base::Crypto::sha256Hex(text))
                });
        }
    }

    for (std::string& l : out)
    {
        l = withoutMode(l);
    }

    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> resultLines(const uds::RunResult& r)
{
    std::vector<std::string> l;
    ::updraft::test::ListOps::append(
        l,
        {
            ::updraft::base::Text::qtArg(
              ::updraft::base::Text::qtArg(
                  ::updraft::base::Text::qtArg(
                      ::updraft::base::Text::qtArg(
                          ::updraft::base::Text::qtArg(
                              ::updraft::base::Text::qtArg(
                                  ::updraft::base::Text::qtArg(
                                      ::updraft::base::Text::qtArg(
                                          std::string(
                                              "R ok=%1 cancelled=%2 crashed=%3 quit=%4 reboot=%5 rolledBack=%6 ops=%7 rows=%8"),
                                          std::string((r.ok) ? "1" : "0")),
                                      std::string((r.cancelled) ? "1" : "0")),
                                  std::string((r.crashed) ? "1" : "0")),
                              std::string((r.quit) ? "1" : "0")),
                          std::string((r.rebootRequired) ? "1" : "0")),
                      std::string((r.rolledBack) ? "1" : "0")),
                  std::to_string(r.opsExecuted)),
              std::to_string(r.journalRows))
        });
    ::updraft::test::ListOps::append(l, { "E " + r.error + " @ " + r.errorFile + ':' + std::to_string(r.errorLine) });
    Json rb = Json().set("ok", r.rollback.ok).set("undone", r.rollback.entriesUndone);
    Json w = Json::Array(), irr = Json::Array();

    for (const std::string& s : r.rollback.warnings)
    {
        w.push(Json(s));
    }

    for (const std::string& s : r.rollback.irreversible)
    {
        irr.push(Json(s));
    }

    rb.set("warnings", w).set("irreversible", irr);
    ::updraft::test::ListOps::append(l, { "B " + rb.dump() });
    ::updraft::test::ListOps::append(l, { "I " + updraft::InstallLogEntry::toJson(r.installLog).dump() });
    ::updraft::test::ListOps::append(l,
    {
        "W " + ::updraft::base::Text::join(r.warnings, std::string(1, '|')),
        "U " + ::updraft::base::Text::join(r.followUps, std::string(1, '|'))
    });
    return l;
}

// One program's install and uninstall in a fresh sandbox, as tokenised lines.
std::vector<std::string> runOnce(const uds::Program& prog, const std::string& payload, const std::string& includeRoot)
{
    ::updraft::test::TempDir dir;
    const std::string root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
    Tokens t;
    t.add(root, std::string("@ROOT@"));
    t.add(payload, std::string("@PAY@"));
    t.add(includeRoot, std::string("@INC@"));
    uds::RunOptions o;
    o.system = uds::SystemContext::sandbox(root);
    o.payloadDir = std::string(payload);
    o.instDir = std::string(root + "/app");
    o.backupDir = std::string(root + "/backup");
    o.allowForeignTarget = true;
    o.maxSteps = 200000;
    RecordingHost host;
    o.host = &host;
    std::vector<std::string> out{ "== install" };
    const uds::RunResult r = uds::Interpreter::run(prog, o);
    ::updraft::test::ListOps::appendAll(
        ::updraft::test::ListOps::appendAll(::updraft::test::ListOps::appendAll(out, host.lines), resultLines(r)),
        snapshot(root, t));
    host.lines.clear();
    ::updraft::test::ListOps::append(out, { "== uninstall" });
    const uds::RunResult u = uds::Interpreter::uninstall(prog, r.installLog, o);
    ::updraft::test::ListOps::appendAll(
        ::updraft::test::ListOps::appendAll(::updraft::test::ListOps::appendAll(out, host.lines), resultLines(u)),
        snapshot(root, t));

    for (std::string& s : out)
    {
        s = t.apply(s);
    }

    return out;
}

// Short scripts aimed at the runtime's text rules: numbers, comparisons, loops, expansion, text files and paths with
// characters beyond ASCII. They run on every target the compiler knows.
class TrapScripts
{
public:
    static std::vector<std::string> all()
    {
        std::vector<std::string> out;

        for (const std::string& body : bodies())
        {
            ::updraft::test::ListOps::append(
                out,
                {
                    ::updraft::base::Text::qtArg(
                      std::string("Product \"p\"\nName \"N\u00e9\"\nVersion \"1.2.3\"\nVar A\nVar B\nVar C\n"
                                  "Section \"s\" S1\n%1\nSectionEnd\n"),
                      body)
                });
        }

        return out;
    }

private:
    static std::vector<std::string> values()
    {
        return
        {
            "", "0", "1", "-1", "+5", " 7", "7 ", "0x10", "010", "1e3", "9223372036854775807", "9223372036854775808",
            "-9223372036854775808", std::string("\xD9\xA1"), std::string("\xEF\xBC\x91"), "abc",
            std::string("\xC3\xA9"), std::string("\xF0\x9F\x98\x80"), "a b", "$$", "x$\\ty", "1.2.3", "1.10.0", "A",
            "a", std::string("\xC3\x9F"), "SS"
        };
    }

    static std::string quoted(const std::string& v) { return '"' + v + '"'; }

    static std::vector<std::string> bodies()
    {
        std::vector<std::string> b;
        const std::vector<std::string> v = values();

        for (const std::string& x : v)
        {
            for (const std::string& y :
            {
                std::string("2"), std::string("0"), std::string("-1"), std::string("x"),
                std::string("9223372036854775807")
            })
            {
                for (const char* op : { "+", "-", "*", "/", "%" })
                {
                    ::updraft::test::ListOps::append(
                        b,
                        {
                            ::updraft::test::TextOps::args(std::string("IntOp $A %1 %2 %3\nDetailPrint \"[$A]\""),
                                                           { quoted(x), op, quoted(y) })
                        });
                }
            }
        }

        for (const std::string& x : v)
        {
            for (const std::string& y : v)
            {
                ::updraft::test::ListOps::append(
                    b,
                    {
                        ::updraft::test::TextOps::args(
                          std::string(
                              "StrCmp %1 %2 eq ne\neq:\nDetailPrint \"eq\"\nGoto end\nne:\nDetailPrint \"ne\"\nend:"),
                          { quoted(x), quoted(y) })
                    });
                std::string ifs;

                for (const char* op : { "==", "!=", "<", "<=", ">", ">=", "V==", "V<", "V>=" })
                {
                    ifs += ::updraft::test::TextOps::args(
                        std::string(
                            "StrCpy $A %1\nStrCpy $B %2\n${If} $A %3 $B\nDetailPrint \"%3 yes\"\n${Else}\nDetailPrint \"%3 no\"\n${EndIf}\n"),
                        { quoted(x), quoted(y), std::string_view(op) });
                }

                ::updraft::test::ListOps::append(b, { ifs });
            }
        }

        for (const std::string& x :
        {
            std::string("1"), std::string("3"), std::string("-2"), std::string(" 2"), std::string("x"),
            std::string("0x2")
        })
        {
            for (const std::string& y :
                 { std::string("3"), std::string("1"), std::string("0"), std::string("y"), std::string("2 ") })
            {
                ::updraft::test::ListOps::append(
                    b,
                    {
                        ::updraft::test::TextOps::args(
                          std::string(
                              "StrCpy $C 0\n${ForEach} $A %1 %2\nIntOp $C $C + 1\n${If} $C > 5\nGoto out\n${EndIf}\nDetailPrint \"$A\"\n${EndForEach}\nout:\nDetailPrint \"done $C\""),
                          { quoted(x), quoted(y) })
                    });
            }
        }

        ::updraft::test::ListOps::append(
            b,
            {
                "StrCpy $A \"v\u00e9\"\nDetailPrint \"$a ${A} $Ab $$INSTDIR $INSTALL_MODE ${NAME} $VERSION $PRODUCT\"",
                "StrCpy $A \"$INSTDIR\"\nStrCpy $B \"$A/$A\"\nDetailPrint \"$B\"\nDetailPrint \"$\\r$\\n$\\t$\\\"$\\'$\\`\""
            });

        for (const std::string& x : v)
        {
            ::updraft::test::ListOps::append(
                b,
                {
                    ::updraft::base::Text::qtArg(
                      std::string(
                          "FileWrite \"$INSTDIR/t.txt\" %1\nFileWrite \"$INSTDIR/t.txt\" %1 /append\nFileReplace \"$INSTDIR/t.txt\" %1 \"<$\\r$\\n>\""),
                      quoted(x))
                });
            ::updraft::test::ListOps::append(
                b,
                {
                    ::updraft::base::Text::qtArg(
                      std::string(
                          "WriteINIStr \"$INSTDIR/a.ini\" %1 %1 %1\nWriteINIStr \"$INSTDIR/a.ini\" \"S\" \"k\" %1\nReadINIStr $A \"$INSTDIR/a.ini\" \"s\" \"K\"\n"
                          "ReadINIStr $B \"$INSTDIR/a.ini\" %1 %1\nDetailPrint \"[$A][$B][$LASTERROR]\"\nDeleteINIStr \"$INSTDIR/a.ini\" %1 %1"),
                      quoted(x))
                });
            ::updraft::test::ListOps::append(
                b,
                {
                    ::updraft::test::TextOps::args(
                      std::string(
                          "JsonSet \"$INSTDIR/a.json\" \"a.b[0]\" %1\nJsonSet \"$INSTDIR/a.json\" \"n\" \"json:%2\"\nJsonGet $A \"$INSTDIR/a.json\" \"a.b[0]\"\n"
                          "JsonGet $B \"$INSTDIR/a.json\" \"n\"\nDetailPrint \"[$A][$B][$LASTERROR]\""),
                      { quoted(x), x })
                });
            ::updraft::test::ListOps::append(
                b,
                {
                    ::updraft::base::Text::qtArg(
                      std::string(
                          "SetOutPath \"$INSTDIR/%1\"\nFileWrite \"x.txt\" \"1\"\nCreateDirectory \"$OUTDIR/d%1\"\nRename \"$OUTDIR/x.txt\" \"$OUTDIR/X%1.txt\"\n"
                          "CopyFiles \"$OUTDIR/X%1.txt\" \"$INSTDIR/copy\"\nIfFileExists \"$INSTDIR/copy/X%1.txt\" yes no\nyes:\nDetailPrint \"yes\"\nno:\nDelete \"$OUTDIR/X%1.txt\""),
                      x)
                });
        }

        for (const std::string& m :
        {
            std::string("755"), std::string("0644"), std::string("4755"), std::string("u+x"), std::string("999"),
            std::string(""), std::string("7777")
        })
        {
            ::updraft::test::ListOps::append(
                b,
                {
                    ::updraft::base::Text::qtArg(
                      std::string(
                          "FileWrite \"$INSTDIR/m\" \"x\"\nChmod \"$INSTDIR/m\" \"%1\"\nSymlink \"m\" \"$INSTDIR/l\"\nRMDir /r \"$INSTDIR/nope\""),
                      m)
                });
        }

        ::updraft::test::ListOps::append(
            b,
            {
                "MessageBox MB_YESNO \"q\" /SD IDNO IDYES y IDNO n\ny:\nDetailPrint \"y\"\nn:\nDetailPrint \"n\"",
                "EnvSet user \"A_B\" \"$INSTDIR\"\nEnvPathAppend user \"$INSTDIR/bin\"\nEnvPathPrepend user \"$INSTDIR/sbin\"\nEnvPathRemove user \"$INSTDIR/bin\""
            });
        return b;
    }
};

// A program with the folders of this replay, its key in the recording, and whether it may run here.
struct Candidate
{
    std::string key;
    std::optional<uds::Program> program;
    std::string payload, includeRoot;

    static Candidate of(const Json& r, Trees& trees, const Corpus& c)
    {
        Candidate k;

        if (!r["program"].isString())
        {
            return k;
        }

        const Replay p = Replay::prepare(r, trees, c);
        std::string text = r["program"].asString();
        k.key = base::Crypto::sha256Hex(r["target"].asString() + "\n" + text + "\n" + r["payloadTree"].dump());
        k.payload = p.options.payloadDir;
        k.includeRoot = p.options.includeRoot;
        std::string filled = ::updraft::base::Text::replaceAll(
            ::updraft::base::Text::replaceAll(text, "@PAY@", k.payload), "@INC@", k.includeRoot);
        k.program = uds::Program::parse(filled);

        if (k.program && !Eligible::program(*k.program))
        {
            k.program.reset();
        }

        return k;
    }

    static Candidate ofScript(const std::string& source, const std::string& target)
    {
        Candidate k;
        uds::CompileOptions o;
        o.target = *uds::Target::parse(target);
        const uds::CompileResult r = uds::compileSource("trap.uds", source, o);

        if (!r.program)
        {
            return k;
        }

        k.key = base::Crypto::sha256Hex("trap\n" + target + "\n" + r.program->dump());

        if (Eligible::program(*r.program))
        {
            k.program = r.program;
        }

        return k;
    }
};

// Everything the oracle runs: the corpus programs, then the trap scripts on each target.
std::vector<std::pair<std::string, Candidate>> candidates(const Corpus& c, Trees& trees)
{
    std::vector<std::pair<std::string, Candidate>> out;

    for (const Json& r : c.records)
    {
        out.emplace_back(q(r, "name"), Candidate::of(r, trees, c));
    }

    for (const std::string& s : TrapScripts::all())
    {
        for (const char* t : { "linux-x64", "windows-x64", "macos-arm64" })
        {
            out.emplace_back(s.substr(0, 300), Candidate::ofScript(s, t));
        }
    }

    return out;
}

bool isPrivate(std::string s)
{
    s = ::updraft::base::Text::replaceAll(s, std::string("@ROOT@/home/"), "");

    for (const char* p : { "/Users/", "/home/", "/var/folders/", "/private/", "C:\\Users" })
    {
        if (::updraft::base::Text::contains(s, std::string_view(p)))
        {
            return true;
        }
    }

    return false;
}

} // namespace

class TstUdsRunTrace
{
public:
    void record()
    {
        if (::updraft::test::Env::get("UPDRAFT_UDS_RUNTRACE_RECORD").empty())
        {
            UPDRAFT_SKIP("set UPDRAFT_UDS_RUNTRACE_RECORD=1 to record the runtime traces again");
        }

        Corpus c;
        std::string why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), (why).c_str());
        Trees trees(c);
        std::map<std::string, std::vector<std::string>> runs;
        int unstable = 0, leaky = 0;

        for (const auto& [name, k] : candidates(c, trees))
        {
            if (!k.program || runs.count(k.key))
            {
                continue;
            }

            const std::vector<std::string> a = runOnce(*k.program, k.payload, k.includeRoot),
                                           b = runOnce(*k.program, k.payload, k.includeRoot);

            if (a != b)
            {
                ++unstable;
                continue;
            }

            if (isPrivate(::updraft::base::Text::join(a, std::string(1, '\n'))))
            {
                ++leaky;
                continue;
            }

            runs[k.key] = a;
        }

        std::string text;

        for (const auto& [key, lines] : runs)
        {
            Json l = Json::Array();

            for (const std::string& s : lines)
            {
                l.push(Json(s));
            }

            text += Json().set("key", key).set("lines", l).dump() + "\n";
        }

        REQUIRE(base::Fs::writeFileAtomic(kTraces, pkg::ZstdCompressor::compress(text, 19),
                                          base::Fs::Access::KeepOrShared));
        ::updraft::test::Log::info(
            "recorded %zu runs; left out %d that differ between two runs and %d that name a home or temp folder",
            runs.size(), unstable, leaky);
    }

    // What Windows cannot do, a run recorded elsewhere agrees up to, and that op fails there: a symlink (refused by
    // design, Files::makeSymlink) or a name Windows does not allow.
    static bool refusedOnWindows(const std::vector<std::string>& have, std::ptrdiff_t at)
    {
#ifdef _WIN32
        if (at >= std::ssize(have) || !::updraft::base::Text::contains(have[at], " ok=0 "))
        {
            return false;
        }

        const std::string& l = have[at];
        const std::size_t err = l.find(" err=");

        if (err == std::string::npos)
        {
            return false;
        }

        const std::string why = l.substr(err, l.find(" changed=", err) - err);
        // a name ending in a space or a dot, or holding a control character or one of < > " | ? *
        static const std::regex trailing(R"([^/.][ .](/|$|:))");
        static const std::regex forbidden("[\x01-\x1f<>\"|?*]");
        return ::updraft::base::Text::contains(why, "symlinks are not supported on this platform") ||
               std::regex_search(why, trailing) || std::regex_search(why, forbidden);
#else
        (void)have;
        (void)at;
        return false;
#endif
    }

    // The traces come from a filesystem that ignores case (macOS): there "x.txt" -> "X.txt" is refused as already there,
    // where a case-sensitive one (Linux) renames it.
    static bool caseOnlyRename(const std::vector<std::string>& want, const std::vector<std::string>& have,
                               std::ptrdiff_t at)
    {
        if (!caseSensitive() || at >= std::ssize(want) || at >= std::ssize(have))
        {
            return false;
        }

        static const std::regex rename(
            R"(^T \S+ op Rename \[([^|\]]*)\|([^\]]*)\] ok=0 .* err=rename target .* already exists )");
        std::smatch m;

        if (!std::regex_search(want[at], m, rename) || m[1] == m[2])
        {
            return false;
        }

        return ::updraft::base::Text::lowerUnicode(m[1].str()) == ::updraft::base::Text::lowerUnicode(m[2].str()) &&
               ::updraft::base::Text::contains(have[at], " ok=1 ");
    }

    // The traces are older than Strings::windowsCommand: a file type's command with a quotation mark inside a word is now
    // stored the way Windows reads it, so only the bytes of the registry's stand-in differ.
    static bool commandStoredForWindows(const uds::Program& p, const std::vector<std::string>& want,
                                        const std::vector<std::string>& have, std::ptrdiff_t at)
    {
        if (want.size() != have.size() || at >= std::ssize(want) || !want[at].starts_with("f sys/registry.json ") ||
            !have[at].starts_with("f sys/registry.json "))
        {
            return false;
        }

        for (const auto& s : p.sections)
        {
            for (const auto& in : s.code)
            {
                if (in.op == "RegisterFileAssoc" && uds::Strings::windowsCommand(in.args[1]) != in.args[1])
                {
                    return true;
                }
            }
        }

        return false;
    }

    // Nor did an empty value stay a word of its own, as it does now: --x "".
    static bool emptyWordKept(const std::vector<std::string>& want, const std::vector<std::string>& have,
                              std::ptrdiff_t at)
    {
        return at < std::ssize(want) && at < std::ssize(have) && ::updraft::base::Text::contains(have[at], " \"\"]") &&
               ::updraft::base::Text::replaceAll(have[at], " \"\"]", " ]") == want[at];
    }

    static bool caseSensitive()
    {
        static const bool sensitive = []
        {
            const ::updraft::test::TempDir d;
            ::updraft::base::Fs::writeFileAtomic(d.filePath("case"), "x");
            return !::updraft::base::Fs::existsAny(d.filePath("CASE"));
        }();
        return sensitive;
    }

    void replaysEveryRecordedRun()
    {
        ::updraft::test::File f(kTraces);
        REQUIRE_MESSAGE(f.open(::updraft::test::File::ReadOnly), (kTraces).c_str());
        const std::string packed = f.readAll();
        std::string text;
        pkg::ZstdDecompressor z;
        REQUIRE((!z.feed(std::string_view(packed.c_str(), std::size_t(packed.size())),
                         [&](std::string_view d)
                         {
                             text.append(d);
                             return true;
                         }) &&
                 z.finished()));
        std::map<std::string, std::vector<std::string>> want;

        for (const std::string& line : base::Text::split(text, '\n'))
        {
            if (line.empty())
            {
                continue;
            }

            const auto j = Json::parse(line);
            REQUIRE(j);
            std::vector<std::string> l;

            for (const Json& s : (*j)["lines"].array())
            {
                ::updraft::test::ListOps::append(l, { snapshotForm(s.asString()) });
            }

            want[(*j)["key"].asString()] = l;
        }

        REQUIRE(want.size() > 300);
        Corpus c;
        std::string why;
        REQUIRE_MESSAGE(readCorpus(&c, &why), (why).c_str());
        Trees trees(c);
        std::set<std::string> seen;
        int failures = 0;

        for (const auto& [name, k] : candidates(c, trees))
        {
            const auto w = want.find(k.key);

            if (!k.program || w == want.end() || !seen.insert(k.key).second)
            {
                continue;
            }

            const std::vector<std::string> have = runOnce(*k.program, k.payload, k.includeRoot);

            if (have == w->second)
            {
                continue;
            }

            std::ptrdiff_t i = 0;

            while (i < std::ssize(have) && i < std::ssize(w->second) && have[i] == w->second[i])
            {
                ++i;
            }

            if (refusedOnWindows(have, i) || caseOnlyRename(w->second, have, i) || emptyWordKept(w->second, have, i) ||
                commandStoredForWindows(*k.program, w->second, have, i))
            {
                continue;
            }

            if (++failures > 5)
            {
                continue;
            }

            ::updraft::test::Log::warning().noquote() << "RUN DIFFERS" << name << "at line" << i
                                                      << "\n want:" << ::updraft::test::ListOps::value(w->second, i)
                                                      << "\n have:" << ::updraft::test::ListOps::value(have, i);
        }

        UPDRAFT_COMPARE(seen.size(), want.size());
        UPDRAFT_COMPARE(failures, 0);
    }
};

UPDRAFT_CASE(TstUdsRunTrace, record)
UPDRAFT_CASE(TstUdsRunTrace, replaysEveryRecordedRun)
