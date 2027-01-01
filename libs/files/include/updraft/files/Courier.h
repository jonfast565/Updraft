// +--------------------------------------------------------------------------------------------------+
// | File:        Courier.h                                                                           |
// | Description: Brings files from elsewhere and takes them there: over a session, or over the fleet |
// |              server's shelf.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Item.h"
#include "updraft/files/Operation.h"
#include "updraft/files/Piece.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace updraft::files
{

// Brings files from elsewhere and takes them there: over a session, or over the fleet server's shelf. Nothing here
// waits: what isn't there yet comes later, and whoever waits is woken. Any thread.
class Courier
{
public:
    enum class Got
    {
        Yes,
        Later,
        Away,  // the other side isn't there now: another time
        Failed // for good, with a code
    };

    // What comes to this machine.
    class Incoming
    {
    public:
        virtual ~Incoming() = default;
        virtual Got items(std::vector<Item>* out, std::string* why) = 0; // what it is, folders before what is in them
        virtual void from(std::size_t item, std::uint64_t at) = 0;       // begin there
        virtual Got next(Piece* piece, std::string* why) = 0;
        virtual void dealtWith(std::size_t bytes) = 0;      // there is room for as many again
        virtual void finished(const std::string& code) = 0; // "" = all of it is here
    };

    // What leaves it.
    class Outgoing
    {
    public:
        virtual ~Outgoing() = default;
        virtual Got offer(const std::vector<Item>& items, std::string* why) = 0;
        virtual Got begin(std::size_t* item, std::uint64_t* at,
                          std::string* why) = 0; // where the other side wants it from
        virtual Got room(std::string* why) = 0;
        virtual void put(Piece piece) = 0;
        virtual Got arrived(std::string* why) = 0;        // all of it, and the other side has it
        virtual void failed(const std::string& code) = 0; // it can't be had, unless the other side knows already
    };

    virtual ~Courier() = default;
    // null: nobody is there for it now
    virtual std::shared_ptr<Incoming> incoming(const Operation& operation) = 0;
    virtual std::shared_ptr<Outgoing> outgoing(const Operation& operation) = 0;
};

} // namespace updraft::files
