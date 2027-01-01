// +--------------------------------------------------------------------------------------------------+
// | File:        FoundPlace.h                                                                        |
// | Description: A server that was found and has worked, as it is kept: the whole answer, so that    |
// |              its proof is checked again each time.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/discover/Export.h"
#include "updraft/discover/Place.h"
#include "updraft/model/CarriedProof.h"
#include "updraft/model/Trust.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::discover
{

// A server that was found and has worked, as it is kept: the whole answer, so that its proof is checked again each
// time. A server whose account was taken out of the trust file since is not gone to any more. It stands in for one
// address of the settings: once those name another one, it is over.
class UPDRAFT_DISCOVER_EXPORT FoundPlace
{
public:
    static constexpr std::size_t kMaxBytes = CarriedProof::kMaxBytes;

    FoundPlace() = default; // none

    // `files`: the trust file the answer was checked with, for a machine that joined a moment ago and has none yet.
    FoundPlace(std::string_view instead, std::string answer, CarriedProof::Files files = {})
        : m_instead(originOf(instead)),
          m_answer(std::move(answer)),
          m_files(std::move(files))
    {}

    static FoundPlace parse(std::string_view text); // none when it can't be read
    std::string dump() const;                       // "" for none

    // Only the server of an address: "https://fleet.example.com:8444"; "" when it is none of a web server.
    static std::string originOf(std::string_view url);

    bool empty() const { return m_answer.empty(); }

    const CarriedProof::Files& files() const { return m_files; } // not checked

    // nullopt when it doesn't stand in for that address, or its server is none of the fleet's (any more).
    std::optional<Place> place(std::string_view instead, const Trust& trust, std::string_view machine,
                               base::TimePoint now) const;

private:
    std::string m_instead;
    std::string m_answer;
    CarriedProof::Files m_files;
};

} // namespace updraft::discover
