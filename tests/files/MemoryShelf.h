// +--------------------------------------------------------------------------------------------------+
// | File:        MemoryShelf.h                                                                       |
// | Description: A shelf in memory that answers at once, and can be away, lose an answer or change a |
// |              byte.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Parcel.h"
#include "updraft/files/Shelf.h"

#include <algorithm>
#include <string>

// A shelf in memory that answers at once, and can be away, lose an answer or change a byte.
class MemoryShelf : public updraft::files::Shelf
{
public:
    void get(std::uint64_t chunk, std::size_t count, Done done) override
    {
        if (!there())
        {
            return done({});
        }

        constexpr std::size_t kEach = updraft::files::Parcel::kLocked;

        done({ 200, bytes.substr(std::min<std::size_t>(bytes.size(), chunk * kEach), count * kEach), 0, {} });
    }

    void begin(std::uint64_t whole, const std::string& with, Done done) override
    {
        if (!there())
        {
            return done({});
        }

        if (whole != size || with != letter)
        {
            bytes.clear();
        }

        size = whole;
        letter = with;
        done(state(200));
    }

    void put(std::uint64_t chunk, std::string more, Done done) override
    {
        const bool lost = loseAnswer == 0;

        loseAnswer -= loseAnswer >= 0 ? 1 : 0;

        if (!there())
        {
            return done({});
        }

        if (chunk * updraft::files::Parcel::kLocked != bytes.size())
        {
            return done(state(409));
        }

        bytes += more;
        done(lost ? Answer{} : state(200));
    }

    std::string bytes;
    std::string letter;
    std::uint64_t size = 0;
    int left = -1;       // so many answers, and then nobody is there
    int loseAnswer = -1; // the answer to this put gets lost

private:
    bool there()
    {
        left -= left > 0 ? 1 : 0;
        return left != 0;
    }

    Answer state(int status) const { return { status, {}, updraft::files::Parcel::chunks(bytes.size()), {} }; }
};
