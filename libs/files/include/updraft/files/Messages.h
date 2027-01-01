// +--------------------------------------------------------------------------------------------------+
// | File:        Messages.h                                                                          |
// | Description: What travels inside the sealed records of a session with files.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/files/Facts.h"
#include "updraft/files/Item.h"
#include "updraft/files/Listed.h"
#include "updraft/files/Look.h"
#include "updraft/files/Operation.h"
#include "updraft/files/Piece.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::files
{

// What travels inside the sealed records of a session with files. A message with a wrong length, an unknown kind or a
// value out of range is refused whole, and the session ends. Every question has a number, which its answers carry.
struct Messages
{
    static constexpr std::size_t kPart = 64 * 1024; // about what one message of a list holds
    static constexpr std::size_t kRows = 500;
    static constexpr std::size_t kCode = 40;

    enum class Change : std::uint8_t
    {
        Pause,
        Resume,
        Remove
    };

    // from the console
    struct Ready
    {}; // the machine was recognised

    struct Ping
    {
        std::uint64_t stamp = 0;
    };

    struct Page
    {
        std::uint32_t id = 0;
        Look look;
        bool fresh = false; // the folder is read again
        std::uint32_t from = 0;
        std::uint16_t count = 0; // up to kRows
        std::string near = {};   // the page with this name on it, if there is one
    };

    struct There
    {
        std::uint32_t id = 0;
        std::vector<std::string> paths;
    }; // which of these exist

    struct Measure
    {
        std::uint32_t id = 0;
        std::vector<std::string> paths;
    }; // how much is it, before it is deleted

    struct Inspect
    {
        std::uint32_t id = 0;
        std::string path;
    }; // all that the system knows about it

    struct Peek
    {
        static constexpr std::uint32_t kMost = 64 * 1024;

        std::uint32_t id = 0;
        std::string path;
        std::uint64_t at = 0;
        std::uint32_t most = 0;
    }; // a part of a file, to be looked at

    struct Find
    {
        std::uint32_t id = 0;
        std::string folder;   // "" = everywhere
        std::string text;     // "" = no longer
        bool folders = false; // nothing else: a search of its own, beside the one for everything
    }; // names in a folder and everything below; a new one takes the place of the one before

    struct Add
    {
        std::uint32_t id = 0;
        Operation op;
    };

    struct Alter
    {
        std::uint32_t id = 0;
        std::uint64_t number = 0;
        Change change = Change::Pause;
    };

    // from the machine
    struct Welcome
    {
        std::uint32_t seconds = 0;
        bool change = false;
        bool limited = false; // to the folders its owner named
        std::uint32_t atOnce = 1;
        std::string system;
    };

    struct Paged
    {
        static constexpr std::uint32_t kNone = 0xffffffff;
        static constexpr std::uint32_t kMost = 100'000'000; // more than any folder has

        std::uint32_t id = 0;
        std::uint32_t total = 0; // rows there are of what is looked for
        std::uint32_t all = 0;   // and in the folder
        std::uint32_t from = 0;
        std::uint32_t at = kNone; // where the name that was asked for is
        std::vector<Entry> items;
    };

    struct Present
    {
        std::uint32_t id = 0;
        std::vector<std::string> paths; // those that do
    };

    struct Measured
    {
        std::uint32_t id = 0;
        std::uint64_t items = 0;
        std::uint64_t bytes = 0;
    };

    struct Inspected
    {
        std::uint32_t id = 0;
        Entry entry;
        Facts facts;
    };

    struct Part
    {
        std::uint32_t id = 0;
        std::uint64_t at = 0;
        std::uint64_t size = 0; // of the whole file, now
        std::string bytes;
    };

    struct Found
    {
        std::uint32_t id = 0;
        std::uint64_t looked = 0;
        std::uint32_t count = 0;
    }; // how the search stands; what it found is paged

    struct Done
    {
        std::uint32_t id = 0;
        std::string code;         // "" = it was done, or all of it was sent
        std::uint64_t number = 0; // of a new operation
    };

    struct Rows
    {
        bool all = false; // a part of everything there is: others are gone
        bool last = true; // of its parts
        std::vector<Listed> items;
    };

    struct Pong
    {
        std::uint64_t stamp = 0;
    };

    // from either: files on their way. `op` is the machine's number for the operation.
    struct Want
    {
        std::uint64_t op = 0;
    }; // whoever takes it is ready to hear what it is

    struct Offer
    {
        std::uint64_t op = 0;
        bool last = false;
        std::vector<Item> items;
    };

    struct Go
    {
        std::uint64_t op = 0;
        std::uint32_t turn = 0; // what was sent for an earlier one is dropped
        std::uint32_t item = 0;
        std::uint64_t at = 0;
    };

    struct Bytes
    {
        std::uint64_t op = 0;
        std::uint32_t turn = 0;
        Piece piece;
    };

    struct Took
    {
        std::uint64_t op = 0;
        std::string code;
    }; // all of it; or why it can't be

    struct Stop
    {
        std::uint64_t op = 0;
    }; // nothing more of it now

    struct Ack
    {
        std::uint64_t total = 0;
    }; // bytes of Paged, Part, Offer and Bytes messages dealt with so far

    struct Bye
    {
        std::string reason;
    };
};

} // namespace updraft::files
