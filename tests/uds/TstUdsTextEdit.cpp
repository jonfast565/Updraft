#include "Seg.h"
#include "support/AnswerFile.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/IniText.h"
#include "updraft/uds/JsonPath.h"

#include <array>
#include <cstddef>
#include <iterator>
#include <string>
#include <vector>

using namespace updraft::uds;
using updraft::base::Json;

namespace reference
{

bool parsePath(const std::string& path, std::vector<Seg>* out, std::string* err)
{
    static const ::updraft::test::Regex part(std::string("^([^\\[\\]]*)((?:\\[[0-9]+\\])*)$"));
    static const ::updraft::test::Regex idx(std::string("\\[([0-9]+)\\]"));

    if (path.empty())
    {
        *err = std::string("empty JSON path");

        return false;
    }

    for (const std::string& p : ::updraft::base::Text::split(path, '.'))
    {
        const auto match = part.match(p);

        if (!match.hasMatch() || (match.captured(1).empty() && match.captured(2).empty()))
        {
            *err = ::updraft::base::Text::qtArg(std::string("invalid JSON path '%1'"), path);

            return false;
        }

        if (!match.captured(1).empty())
        {
            (*out).push_back({ match.captured(1), -1 });
        }

        auto it = idx.globalMatch(match.captured(2));
        while (it.hasNext())
        {
            bool ok = false;
            const int n = ::updraft::test::TextOps::toInt(it.next().captured(1), &ok);

            if (!ok || n > 100000)
            {
                *err = ::updraft::base::Text::qtArg(std::string("array index out of range in '%1'"), path);

                return false;
            }

            (*out).push_back({ std::string(), n });
        }
    }

    return true;
}

} // namespace reference

class TstUdsTextEdit
{
public:
    // Mutation fuzz: paths and INI bytes with random edits; the path parser accepts exactly what Qt's did.
    void mutatedInputs()
    {
        ::updraft::test::Random r(7);
        const std::string alphabet = "ab.[]0123456789x]\xc3\xa9 [\x00";
        const std::string seeds[] = { "a.b[2].c", "[0][1]", "x[100000]", "a.b", "é[3].k" };
        for (int i = 0; i < 20000; ++i)
        {
            std::string seed = seeds[r.bounded(int(std::size(seeds)))];

            for (int m = r.bounded(4); m >= 0; --m)
            {
                const int at = seed.empty() ? 0 : r.bounded(int(seed.size()) + 1);
                switch (r.bounded(3))
                {
                case 0:
                    seed.insert(at, 1, alphabet[r.bounded(int(alphabet.size()))]);
                    break;
                case 1:
                    if (at < std::ssize(seed))
                    {
                        seed.erase(at, 1);
                    }

                    break;
                default:
                    if (at < std::ssize(seed))
                    {
                        seed[at] = alphabet[r.bounded(int(alphabet.size()))];
                    }
                }
            }

            const std::string path = std::string(seed);
            std::vector<reference::Seg> segs;
            std::string qe;
            std::string text;
            const bool qtOk = reference::parsePath(path, &segs, &qe);
            const auto mine = JsonPath::parse(path, &text);

            REQUIRE_MESSAGE(qtOk == bool(mine), ::updraft::base::Crypto::toHex(seed).c_str());

            if (!qtOk)
            {
                UPDRAFT_COMPARE(text, qe);
            }

            IniText ini = IniText::parse(std::string(seed.c_str(), std::size_t(seed.size())));

            ini.set("a", "b", "c");
            REQUIRE(ini.get("a", "b").value_or("") == "c");
        }
    }

    // JsonSet and JsonGet on every one of these documents, as answers/json-edits.txt has them.
    void jsonIsChangedInPlace()
    {
        static const char* const kDocuments[] =
        {
            "{}", "[]", R"({"a":{"b":[1,{"c":null}]},"n":null,"s":"x","t":true,"d":0.1})", R"([[1,2],{"k":"v"}])", "5",
            "{bad"
        };

        static const char* const kPaths[] =
        {
            "a", "a.b", "a.b[0]", "a.b[1].c", "a.b[2]", "a.b[9]", "[0]", "[0][1]", "[2]", "n.x", "n[0]", "n[1]", "s.x",
            "s[0]", "t", "d", "a[0]", "\u00e9[0].k", "", "a..b", "a[", "a[x]", "a[-1]", "[100000]", "a]"
        };

        std::string text = "# path, what is there, and the document (without line breaks) once \"v\" is set there\n";

        for (const char* document : kDocuments)
        {
            text += std::string("## ") + document + "\n";

            for (const char* path : kPaths)
            {
                std::string err;
                auto doc = JsonPath::document(document, &err);
                const auto at = JsonPath::parse(path, &err);

                text += std::string(path) + "\t";

                if (!doc || !at)
                {
                    text += "no: " + err + "\n";
                    continue;
                }

                const Json* found = at->get(*doc);

                text += (found ? Json(JsonPath::text(*found)).dump() : "-") + "\t";
                text += (at->set(*doc, Json("v"), &err) ? doc->dump() : "no: " + err) + "\n";
            }
        }

        text += "# a value as a script gives it, and as it is written\n";

        for (const char* value :
             {
                 "x", "", "5", "json:5", "json:0.1", "json:[1,{\"a\":null}]", "json:{\"b\":1,\"a\":[]}", "json:",
                 "json:1,2", "json:{", "json: \"x\" ", "\u00e9\n"
             })
        {
            std::string err;
            const auto json = JsonPath::value(value, &err);

            text += Json(value).dump() + "\t" + (json ? Json(JsonPath::write(*json)).dump() : "no: " + err) + "\n";
        }

        updraft::test::AnswerFile::compare(UDS_ANSWERS "/json-edits.txt", text);
    }

    // Comments, order, spacing and line ends of somebody else's file stay as they are.
    void iniFilesKeepTheirForm()
    {
        IniText ini = IniText::parse("; mine\r\ntop=1\r\n\r\n[ One ]\r\nKey = old\r\nother=2\r\n\r\n[Two]\r\n");

        REQUIRE(!ini.get("", "top")); // what stands above the first section is kept and never read
        UPDRAFT_COMPARE(ini.get("one", "KEY").value_or("-"), std::string("old"));
        REQUIRE((!ini.get("one", "top") && !ini.get("three", "x")));
        ini.set("one", "key", "new");
        ini.set("Two", "a", "b");
        ini.set("Three", "c", "d");
        REQUIRE((ini.remove("One", "other") && !ini.remove("One", "other") && !ini.remove("None", "x")));

        const std::string changed = ini.serialize();

        REQUIRE_MESSAGE(changed.find("; mine\r\ntop=1\r\n") == 0, changed);
        REQUIRE_MESSAGE(changed.find("other") == std::string::npos, changed);

        const IniText again = IniText::parse(changed);

        UPDRAFT_COMPARE(again.serialize(), changed);
        UPDRAFT_COMPARE(again.get("One", "Key").value_or("-"), std::string("new"));
        UPDRAFT_COMPARE(again.get("Two", "a").value_or("-"), std::string("b"));
        UPDRAFT_COMPARE(again.get("Three", "c").value_or("-"), std::string("d"));
    }

    void otherBytesAndBareValues()
    {
        std::string err;

        REQUIRE((!JsonPath::document("5", &err) && !JsonPath::document("{\"a\":1} x", &err)));

        const auto twice = JsonPath::document("{\"a\":1,\"a\":2}", &err);

        REQUIRE(twice);
        UPDRAFT_COMPARE((*twice)["a"].asNumber(), 2.0); // the last one wins

        IniText ini = IniText::parse("[S]\nraw=\xff\xfe\n"); // not UTF-8: its bytes stay

        ini.set("S", "k", "v");
        UPDRAFT_COMPARE(ini.serialize(), std::string("[S]\nraw=\xff\xfe\nk=v\n"));
    }

    // Updraft reads its own lines in a person's shell profile again; a damaged one counts as none.
    void linesInAShellProfile()
    {
        EnvSnippet snippet;

        snippet.vars =
        {
            {
                "JAVA_HOME",
                "/opt/a b"
            },
            {
                "Q",
                "it's\n$HOME"
            },
            {
                "E",
                ""
            }
        };

        snippet.append = { "/opt/acme/bin", "/it's" };
        snippet.prepend = { "/\u00e9 first" };

        const std::string shell = snippet.toShell("acme.app");
        const EnvSnippet back = EnvSnippet::fromShell(shell);

        REQUIRE_MESSAGE((back.vars == snippet.vars && back.append == snippet.append && back.prepend == snippet.prepend),
                        shell);
        UPDRAFT_COMPARE(back.toShell("acme.app"), shell);
        updraft::test::AnswerFile::compare(UDS_ANSWERS "/shell-profile.txt", shell);

        const std::size_t model = shell.find("# updraft-model: ") + 17;

        REQUIRE(EnvSnippet::fromShell(shell.substr(0, model) + "[" + shell.substr(model + 1)).empty());
        REQUIRE((EnvSnippet::fromShell("export A=1\n").empty() && EnvSnippet::fromShell("").empty()));
        UPDRAFT_COMPARE(EnvSnippet::fromPathsD("/a b\n\n/c\n").append, (std::vector<std::string>{ "/a b", "/c" }));
        REQUIRE((back.hasPath("/it's") && !back.hasPath("/it")));
    }
};

UPDRAFT_CASE(TstUdsTextEdit, mutatedInputs)
UPDRAFT_CASE(TstUdsTextEdit, jsonIsChangedInPlace)
UPDRAFT_CASE(TstUdsTextEdit, iniFilesKeepTheirForm)
UPDRAFT_CASE(TstUdsTextEdit, otherBytesAndBareValues)
UPDRAFT_CASE(TstUdsTextEdit, linesInAShellProfile)
