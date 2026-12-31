// Mutated scripts through everything that reads a script's text (language detection, the warnings, the colouring), and
// mutated answers and output through the combined results.
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/results/IgnoreRules.h"
#include "updraft/results/PlainText.h"
#include "updraft/results/ResultFile.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptLexer.h"
#include "updraft/script_text/ScriptLexState.h"
#include "updraft/script_text/ScriptLint.h"
#include "updraft/script_text/ScriptSpan.h"
#include "updraft/script_text/ScriptTemplate.h"

using namespace updraft;
using namespace updraft::fleet;

class TstFuzzScripts
{
public:
    // Whatever the text is, the spans are in order, inside their line and do not overlap, and the state is the same
    // twice.
    void colouringHoldsItsShape()
    {
        ::updraft::test::Random rng(0x1E8E);
        std::vector<std::string> seeds;

        for (const ScriptTemplate& t : ScriptTemplate::all())
        {
            seeds.push_back(t.body);
        }

        seeds.push_back(
            "cat <<EOF <<-'B' <<\"C\"\n${x\nEOF\n s{a{b}}{c}gx; tr/a/b/; =begin\n=cut\n@\"\n\"@ <# (* /* ''' `");

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::u16string text = base::Text::toUtf16(
                base::Text::sanitizeUtf8(mutate(rng, seeds[rng.bounded(std::uint32_t(seeds.size()))])));
            const std::string& id = ScriptLanguages::ids()[rng.bounded(std::uint32_t(ScriptLanguages::ids().size()))];
            const ScriptLexer* lexer = ScriptLexer::forInterpreter(id);
            ScriptLexState state;
            ScriptLexState scriptLexState;
            for (std::size_t from = 0; from <= text.size();)
            {
                const std::size_t end = std::min(text.find(u'\n', from), text.size());
                const std::u16string_view line = std::u16string_view(text).substr(from, end - from);

                int last = 0;
                for (const ScriptSpan& s : lexer->line(line, &state))
                {
                    REQUIRE(s.offset >= last);
                    REQUIRE(s.length > 0);
                    last = s.offset + s.length;
                    REQUIRE(std::size_t(last) <= line.size());
                }

                lexer->line(line, &scriptLexState);
                REQUIRE(state == scriptLexState);
                from = end + 1;
            }
        }
    }

    void detectionAndWarningsTakeAnyBytes()
    {
        ::updraft::test::Random rng(0xDE7EC7);
        const std::string seed =
            "#!/usr/bin/env -S A=1 python3.12 -I\r\npassword = 'hunter22'\nimport x\n\xE2\x80\xAE sk-\xC2\xA0 --token\n";
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string body = mutate(rng, seed);
            const std::string file = mutate(rng, "C:\\dir/file.name.PS1");
            const auto languages = ScriptLanguages::detect(file, body);

            REQUIRE((languages.id.empty() || ScriptLanguages::find(languages.id)));

            for (const std::string& id : ScriptLanguages::ids())
            {
                ScriptLint::check(id, body, { "windows-x64", "linux" });

                const std::string bytes = ScriptLanguages::fileBytes(id, body);

                REQUIRE(bytes.compare(bytes.size() - body.size(), body.size(), body) ==
                        0); // only ever something before it
            }
        }
    }

    // Whatever a server or a machine sends, a report has its shape and nothing a terminal acts on gets through.
    void resultsTakeAnyAnswerAndAnyText()
    {
        ::updraft::test::Random rng(0x2E5);
        const std::string answer =
            R"({"machines":[{"machine":"00112233aabbccdd","outcome":"applied","code":"","final":true,"exit_code":0,"bytes":5,"output_bytes":5,"checks":[{"name":"a","pass":true}],
 "started":"2026-12-20T10:00:00Z","received":"2026-12-20T10:00:09Z","truncated":false}],"action":"install","subject":"acme","version":"2.0.0","expired":false,"targets":{"all":true}})";
        const std::string machines =
            R"([{"id":"00112233aabbccdd","label":"web","presence":"Online","host_groups":["lab"],"products":[{"product":"acme","installed":"1.0.0"}]}])";
        const std::string nasty = "a\x1b[31;1mb\x1b]0;t\x07\xC2\x9B"
                                  "2Kc\r\n\xE2\x80\xAE=1+1 web serial=77 \x1bP\x1b\\";
        for (int i = 0; i < kTextIters; ++i)
        {
            results::Sources sources;
            const auto parsed = base::Json::parse(mutate(rng, answer));
            const auto otherParsed = base::Json::parse(mutate(rng, machines));

            sources.commands =
            {
                {
                    "cmd-1",
                    parsed.value_or(base::Json())
                }
            };

            sources.machines = otherParsed.value_or(base::Json());

            const results::Report report = results::Report::read(sources);
            const results::Summary sum = report.summary();

            REQUIRE(sum.finished <= sum.machines);
            REQUIRE(sum.machines == int(report.rows.size()));
            results::ResultFile::summaryText(report);

            const std::string clean = results::PlainText::clean(mutate(rng, nasty));

            for (const char c : clean)
            {
                REQUIRE(((static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) || c == '\n' || c == '\t'));
            }

            REQUIRE(results::ResultFile::csvField(clean).front() == '"');

            if (!report.rows.empty())
            {
                results::IgnoreRules{ true, true, results::IgnoreRules::parse(mutate(rng, "serial=*, pid *")) }.apply(
                    mutate(rng, nasty), report.rows[0]);
            }
        }
    }
};

UPDRAFT_CASE(TstFuzzScripts, colouringHoldsItsShape)
UPDRAFT_CASE(TstFuzzScripts, detectionAndWarningsTakeAnyBytes)
UPDRAFT_CASE(TstFuzzScripts, resultsTakeAnyAnswerAndAnyText)
