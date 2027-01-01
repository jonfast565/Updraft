// +--------------------------------------------------------------------------------------------------+
// | File:        ParcelOut.h                                                                         |
// | Description: Puts files into a parcel on the shelf, and goes on where an earlier try stopped as  |
// |              long as they are the same.                                                          |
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

// Puts files into a parcel on the shelf, and goes on where an earlier try stopped as long as they are the same.
class UPDRAFT_FILES_EXPORT ParcelOut : public Courier::Outgoing, public std::enable_shared_from_this<ParcelOut>
{
public:
    struct Lock
    {
        std::string key;
        std::string letter; // the key, for whoever is to open it; "" where they get it in another way
    };

    static constexpr std::size_t kAtOnce = 16; // chunks

    struct To
    {
        std::shared_ptr<Latch> latch;
        std::shared_ptr<Shelf> shelf;
        // The same list has to give the same key when it is to go on after a restart, and no other list may.
        std::function<Lock(const std::string& list)> lock;
        std::function<void()> wake;
        std::size_t atOnce = kAtOnce; // chunks: fewer where there is little memory
    };

    explicit ParcelOut(To to);

    Courier::Got offer(const std::vector<Item>& items, std::string* why) override;
    Courier::Got begin(std::size_t* item, std::uint64_t* at, std::string* why) override;
    Courier::Got room(std::string* why) override;
    void put(Piece piece) override;
    Courier::Got arrived(std::string* why) override;

    void failed(const std::string& /*code*/) override {} // whoever waits for it hears that from the operation

    std::uint64_t size() const { return m_parcel ? m_parcel->locked() : 0; }

private:
    Courier::Got state(std::string* why) const;
    void fill();
    bool full() const;
    void pump(); // without the latch
    void began(const Shelf::Answer& answer);
    void stored(const Shelf::Answer& answer);
    bool went(const Shelf::Answer& answer); // whether it can go on; else why not is known now
    void startAt(std::uint64_t chunk);

    To m_to;
    std::optional<Parcel> m_parcel;
    Lock m_lock;
    std::string m_plain;
    std::uint64_t m_zeros = 0; // still to come in the place of a file that can't be read
    std::uint64_t m_given = 0; // of the current item
    std::string m_mark;
    std::string m_box; // locked chunks, on their way or about to be
    std::uint64_t m_boxAt = 0;
    std::uint64_t m_next = 0; // chunk to be locked
    std::uint64_t m_have = 0; // that the shelf has
    bool m_asked = false;
    bool m_begun = false;
    bool m_from = false; // where to begin is news
    int m_tries = 0;
    bool m_away = false;
    std::string m_failed;
};

} // namespace updraft::files
