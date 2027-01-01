// +--------------------------------------------------------------------------------------------------+
// | File:        Answer.h                                                                            |
// | Description: A fleet server's answer to a Question: where it is, signed with its own key over    |
// |              the question's random bytes.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/discover/Export.h"
#include "updraft/discover/Place.h"
#include "updraft/discover/Question.h"
#include "updraft/model/Trust.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::discover
{

// A fleet server's answer to a Question: where it is, signed with its own key over the question's random bytes. Who
// answers first counts for nothing. An answer is worth something only once problem() is "", for whoever knows the
// fleet, or knows() its code; what is left is an address to try.
//
//   {"statement": "<base64 of {"format", "random", "fleet", "name", "url"?, "tls"?, "old"?}>", "key", "signature",
//   "code"?}
class UPDRAFT_DISCOVER_EXPORT Answer
{
public:
    static constexpr std::size_t kMaxName = 100;

    struct About
    {
        std::string fleet; // KeyFingerprint of its home root
        std::string name;  // as its root certificate calls it: to show, never to believe
        Place place;
    };

    // "" when the key is not whole or it would not fit. `codeHash`: of the code the question meant, "" = it meant none.
    static std::string make(const Question& to, const About& about, std::string_view secretKey,
                            std::string_view codeHash = {});
    // One that is whole and signed by the key it names, whoever that is.
    static std::optional<Answer> parse(std::string_view text);

    bool isTo(const Question& question) const;   // false: an old one, or to somebody else
    bool knows(std::string_view codeHash) const; // whoever signed it made that code, or was told its hash
    // Whether that is one of the fleet's servers, for this machine ("" for a console): "" or why not.
    std::string problem(const Trust& trust, std::string_view machine, base::TimePoint now) const;

    const About& about() const { return m_about; }

    const Place& place() const { return m_about.place; }

    const std::string& key() const { return m_key; } // the server's, 32 raw bytes

    const std::string& text() const { return m_text; } // as it came, to keep

private:
    static bool isName(const std::string& name);

    static std::string codeProof(std::string_view statement, std::string_view codeHash);

    About m_about;
    std::string m_random;
    std::string m_statement;
    std::string m_key;
    std::string m_code;
    std::string m_text;
};

} // namespace updraft::discover
