// +--------------------------------------------------------------------------------------------------+
// | File:        ParcelIn.h                                                                          |
// | Description: Takes files from a parcel on the shelf: a part at a time, and never more than was   |
// |              asked for.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Courier.h"
#include "updraft/files/Export.h"
#include "updraft/files/Latch.h"
#include "updraft/files/Parcel.h"
#include "updraft/files/Shelf.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::files
{

// Takes files from a parcel on the shelf: a part at a time, and never more than was asked for.
class UPDRAFT_FILES_EXPORT ParcelIn : public Courier::Incoming, public std::enable_shared_from_this<ParcelIn>
{
public:
    static constexpr std::size_t kAtOnce = 16; // chunks

    struct From
    {
        std::shared_ptr<Latch> latch;
        std::shared_ptr<Shelf> shelf;
        std::string key;
        std::uint64_t size = 0; // locked
        std::function<void()> wake;
        std::size_t atOnce = kAtOnce; // chunks: fewer where there is little memory
    };

    explicit ParcelIn(From from);

    Courier::Got items(std::vector<Item>* out, std::string* why) override;
    void from(std::size_t item, std::uint64_t at) override;
    Courier::Got next(Piece* piece, std::string* why) override;

    void dealtWith(std::size_t /*bytes*/) override {}

    void finished(const std::string& code) override;

private:
    Courier::Got waiting(std::string* why); // asks for more, when nothing is on its way
    void ask(std::uint64_t chunk, std::size_t count);
    void came(std::uint64_t chunk, std::size_t count, const Shelf::Answer& answer);
    void take(std::uint64_t chunk, std::string_view locked);
    bool give(Piece* piece);

    From m_from;
    std::optional<Parcel> m_parcel;
    std::string m_plain;       // from m_at on
    std::uint64_t m_at = 0;    // in the whole
    std::uint64_t m_skip = 0;  // of the next chunk: what comes before the place that was asked for
    std::uint64_t m_chunk = 0; // the next one to ask for
    unsigned m_round = 0;      // an answer to an earlier question is not looked at
    bool m_asked = false;
    int m_tries = 0;
    bool m_away = false;
    std::string m_failed;
};

} // namespace updraft::files
