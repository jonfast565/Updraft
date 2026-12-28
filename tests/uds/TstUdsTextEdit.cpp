#include "Seg.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/IniText.h"
#include "updraft/uds/JsonPath.h"

#include <array>
#include <iterator>
#include <string>
#include <vector>

using namespace updraft::uds;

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
};

UPDRAFT_CASE(TstUdsTextEdit, mutatedInputs)
