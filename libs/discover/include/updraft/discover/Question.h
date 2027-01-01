// +--------------------------------------------------------------------------------------------------+
// | File:        Question.h                                                                          |
// | Description: "Where is the server of this fleet?", as one UDP datagram to everybody nearby.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover/Export.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::discover
{

// "Where is the server of this fleet?", as one UDP datagram to everybody nearby. It names no machine. Which fleet is
// meant is told only to those who know its root, or the code: everybody else sees random bytes.
//
//   {"updraft": "find", "format": 1, "for": "fleet" | "code" | "any", "random": "<base64>", "tag"?: "<base64>", "pad"}
//
// It is as long as the longest answer: nobody can have a server send a stranger more than they sent themselves.
class UPDRAFT_DISCOVER_EXPORT Question
{
public:
    static constexpr int kPort = 8445;
    static constexpr std::size_t kBytes = 1200; // fits into one packet everywhere
    static constexpr std::size_t kRandom = 16;

    enum class For
    {
        Fleet, // the one with this root
        Code,  // the one that made this code: for a machine that knows no root yet
        Any    // for a person who picks one and compares its fingerprint
    };

    // `random`: kRandom fresh bytes, by which an answer is known to be to this question.
    static Question fleet(std::string random, std::string_view home); // home: Trust::home(), 32 raw bytes
    static Question code(std::string random, std::string_view hash);  // hash: EnrollCode::hash()
    static Question any(std::string random);
    static std::optional<Question> parse(std::string_view datagram);

    std::string text() const; // kBytes long

    For what() const { return m_for; }

    const std::string& random() const { return m_random; }

    bool meansFleet(std::string_view home) const;
    bool meansCode(std::string_view hash) const;

private:
    Question(For what, std::string random, std::string tag);

    static std::string tagFor(For what, std::string_view random, std::string_view secret);
    static std::string name(For what);

    For m_for;
    std::string m_random;
    std::string m_tag;
};

} // namespace updraft::discover
