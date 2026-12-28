// The runtime's observable behaviour, recorded once and replayed: every compiled program of the compile corpus that
// stays inside a sandbox is installed and uninstalled there, and what the run reports (trace events, details, message
// boxes, the result) and leaves on disk must match tests/uds/runtrace.jsonl.zst. It pins the interpreter while its
// internals move from Qt to std C++.
// To refresh (only when a change of behaviour is intended): UPDRAFT_UDS_RUNTRACE_RECORD=1 tst_uds_runtrace record
#include "Candidate.h"
#include "Corpus.h"
#include "CorpusSupport.h"
#include "Replay.h"
#include "support/Env.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "Tokens.h"
#include "TrapScripts.h"
#include "Trees.h"
#include "UdsRuntraceRecordingHost.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/package/ZstdCompressor.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Strings.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft;
using namespace updraft::test::corpus;
using base::Json;

namespace
{

const std::string kTraces = std::string(UDS_RUNTRACE_FILE);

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
        const std::size_t hash = l.rfind(' ');
        const std::size_t mode = l.rfind(' ', hash - 1);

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
        const fs::path path = it->path();
        const std::string rel = ::updraft::base::Text::nfc(base::Fs::utf8(path.lexically_relative(top)));
        const fs::file_status st = fs::symlink_status(path, ec);
        const int mode = int(st.permissions()) & 07777;
        if (fs::is_symlink(st))
        {
            ::updraft::test::ListOps::append(
                out, { "L " + rel + " -> " + t.apply(base::Fs::utf8(fs::read_symlink(path, ec))) });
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
            const auto data = base::Fs::readFile(base::Fs::utf8(path), 64 << 20);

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

    std::ranges::sort(out);
    return out;
}

std::vector<std::string> resultLines(const uds::RunResult& r)
{
    std::vector<std::string> list;

    ::updraft::test::ListOps::append(
        list,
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
    ::updraft::test::ListOps::append(list,
                                     { "E " + r.error + " @ " + r.errorFile + ':' + std::to_string(r.errorLine) });

    Json rb = Json().set("ok", r.rollback.ok).set("undone", r.rollback.entriesUndone);
    Json array = Json::Array();
    Json irr = Json::Array();

    for (const std::string& s : r.rollback.warnings)
    {
        array.push(Json(s));
    }

    for (const std::string& s : r.rollback.irreversible)
    {
        irr.push(Json(s));
    }

    rb.set("warnings", array).set("irreversible", irr);
    ::updraft::test::ListOps::append(list, { "B " + rb.dump() });
    ::updraft::test::ListOps::append(list, { "I " + updraft::InstallLogEntry::toJson(r.installLog).dump() });
    ::updraft::test::ListOps::append(list,
    {
        "W " + ::updraft::base::Text::join(r.warnings, std::string(1, '|')),
        "U " + ::updraft::base::Text::join(r.followUps, std::string(1, '|'))
    });
    return list;
}

// One program's install and uninstall in a fresh sandbox, as tokenised lines.
std::vector<std::string> runOnce(const uds::Program& prog, const std::string& payload, const std::string& includeRoot)
{
    ::updraft::test::TempDir dir;
    const std::string root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
    Tokens tokens;

    tokens.add(root, std::string("@ROOT@"));
    tokens.add(payload, std::string("@PAY@"));
    tokens.add(includeRoot, std::string("@INC@"));

    uds::RunOptions options;
    options.system = uds::SystemContext::sandbox(root);
    options.payloadDir = std::string(payload);
    options.instDir = std::string(root + "/app");
    options.backupDir = std::string(root + "/backup");
    options.allowForeignTarget = true;
    options.maxSteps = 200000;
    UdsRuntraceRecordingHost host;
    options.host = &host;
    std::vector<std::string> out{ "== install" };
    const uds::RunResult result = uds::Interpreter::run(prog, options);

    ::updraft::test::ListOps::appendAll(
        ::updraft::test::ListOps::appendAll(::updraft::test::ListOps::appendAll(out, host.lines), resultLines(result)),
        snapshot(root, tokens));
    host.lines.clear();
    ::updraft::test::ListOps::append(out, { "== uninstall" });

    const uds::RunResult runResult = uds::Interpreter::uninstall(prog, result.installLog, options);

    ::updraft::test::ListOps::appendAll(
        ::updraft::test::ListOps::appendAll(::updraft::test::ListOps::appendAll(out, host.lines),
                                            resultLines(runResult)),
        snapshot(root, tokens));

    for (std::string& s : out)
    {
        s = tokens.apply(s);
    }

    return out;
}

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

}

class TstUdsRunTrace
{
public:
    void record()
    {
        if (::updraft::test::Env::get("UPDRAFT_UDS_RUNTRACE_RECORD").empty())
        {
            UPDRAFT_SKIP("set UPDRAFT_UDS_RUNTRACE_RECORD=1 to record the runtime traces again");
        }

        Corpus corpus;
        std::string why;

        REQUIRE_MESSAGE(readCorpus(&corpus, &why), (why).c_str());

        Trees trees(corpus);
        std::map<std::string, std::vector<std::string>> runs;
        int unstable = 0;
        int leaky = 0;

        for (const auto& [name, k] : candidates(corpus, trees))
        {
            if (!k.program || runs.count(k.key))
            {
                continue;
            }

            const std::vector<std::string> once = runOnce(*k.program, k.payload, k.includeRoot);

            const std::vector<std::string> list = runOnce(*k.program, k.payload, k.includeRoot);
            if (once != list)
            {
                ++unstable;
                continue;
            }

            if (isPrivate(::updraft::base::Text::join(once, std::string(1, '\n'))))
            {
                ++leaky;
                continue;
            }

            runs[k.key] = once;
        }

        std::string text;

        for (const auto& [key, lines] : runs)
        {
            Json array = Json::Array();

            for (const std::string& s : lines)
            {
                array.push(Json(s));
            }

            text += Json().set("key", key).set("lines", array).dump() + "\n";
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

        const std::string& one = have[at];
        const std::size_t err = one.find(" err=");

        if (err == std::string::npos)
        {
            return false;
        }

        const std::string why = one.substr(err, one.find(" changed=", err) - err);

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

    // The traces come from a filesystem that ignores case (macOS): there "x.txt" -> "X.txt" is refused as already
    // there, where a case-sensitive one (Linux) renames it.
    static bool caseOnlyRename(const std::vector<std::string>& want, const std::vector<std::string>& have,
                               std::ptrdiff_t at)
    {
        if (!caseSensitive() || at >= std::ssize(want) || at >= std::ssize(have))
        {
            return false;
        }

        static const std::regex rename(
            R"(^T \S+ op Rename \[([^|\]]*)\|([^\]]*)\] ok=0 .* err=rename target .* already exists )");
        std::smatch match;

        if (!std::regex_search(want[at], match, rename) || match[1] == match[2])
        {
            return false;
        }

        return ::updraft::base::Text::lowerUnicode(match[1].str()) ==
                   ::updraft::base::Text::lowerUnicode(match[2].str()) &&
               ::updraft::base::Text::contains(have[at], " ok=1 ");
    }

    // The traces are older than Strings::windowsCommand: a file type's command with a quotation mark inside a word is
    // now stored the way Windows reads it, so only the bytes of the registry's stand-in differ.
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
            const ::updraft::test::TempDir dir;

            ::updraft::base::Fs::writeFileAtomic(dir.filePath("case"), "x");
            return !::updraft::base::Fs::existsAny(dir.filePath("CASE"));
        }();

        return sensitive;
    }

    void replaysEveryRecordedRun()
    {
        ::updraft::test::File f(kTraces);

        REQUIRE_MESSAGE(f.open(::updraft::test::File::ReadOnly), (kTraces).c_str());

        const std::string packed = f.readAll();
        std::string text;
        pkg::ZstdDecompressor decompressor;

        const auto sink = [&](std::string_view d)
        {
            text.append(d);
            return true;
        };

        REQUIRE((!decompressor.feed(std::string_view(packed.c_str(), std::size_t(packed.size())), sink) &&
                 decompressor.finished()));

        std::map<std::string, std::vector<std::string>> want;

        for (const std::string& line : base::Text::split(text, '\n'))
        {
            if (line.empty())
            {
                continue;
            }

            const auto parsed = Json::parse(line);

            REQUIRE(parsed);

            std::vector<std::string> list;

            for (const Json& s : (*parsed)["lines"].array())
            {
                ::updraft::test::ListOps::append(list, { snapshotForm(s.asString()) });
            }

            want[(*parsed)["key"].asString()] = list;
        }

        REQUIRE(want.size() > 300);

        Corpus corpus;
        std::string why;

        REQUIRE_MESSAGE(readCorpus(&corpus, &why), (why).c_str());

        Trees trees(corpus);
        std::set<std::string> seen;
        int failures = 0;

        for (const auto& [name, k] : candidates(corpus, trees))
        {
            const auto found = want.find(k.key);

            if (!k.program || found == want.end() || !seen.insert(k.key).second)
            {
                continue;
            }

            const std::vector<std::string> have = runOnce(*k.program, k.payload, k.includeRoot);

            if (have == found->second)
            {
                continue;
            }

            std::ptrdiff_t i = 0;

            while (i < std::ssize(have) && i < std::ssize(found->second) && have[i] == found->second[i])
            {
                ++i;
            }

            if (refusedOnWindows(have, i) || caseOnlyRename(found->second, have, i) ||
                emptyWordKept(found->second, have, i) || commandStoredForWindows(*k.program, found->second, have, i))
            {
                continue;
            }

            if (++failures > 5)
            {
                continue;
            }

            ::updraft::test::Log::warning().noquote() << "RUN DIFFERS" << name << "at line" << i
                                                      << "\n want:" << ::updraft::test::ListOps::value(found->second, i)
                                                      << "\n have:" << ::updraft::test::ListOps::value(have, i);
        }

        UPDRAFT_COMPARE(seen.size(), want.size());
        UPDRAFT_COMPARE(failures, 0);
    }
};

UPDRAFT_CASE(TstUdsRunTrace, record)
UPDRAFT_CASE(TstUdsRunTrace, replaysEveryRecordedRun)
