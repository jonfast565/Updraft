// +--------------------------------------------------------------------------------------------------+
// | File:        Shelf.h                                                                             |
// | Description: Where one parcel lies between those who give and take it: the fleet server, which   |
// |              can't read it.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace updraft::files
{

// Where one parcel lies between those who give and take it: the fleet server, which can't read it. Nothing here waits;
// the answer comes later, on any thread, or at once where there is only one.
class Shelf
{
public:
    struct Answer
    {
        int status = 0;         // as HTTP has them; 0: nobody answered
        std::string bytes;      // what was asked for
        std::uint64_t have = 0; // chunks of it that are there
        std::string code;       // why not
    };

    using Done = std::function<void(Answer)>;

    virtual ~Shelf() = default;
    virtual void get(std::uint64_t chunk, std::size_t count, Done done) = 0;
    virtual void begin(std::uint64_t size, const std::string& letter, Done done) = 0; // the same one again goes on
    virtual void put(std::uint64_t chunk, std::string bytes, Done done) = 0;
};

} // namespace updraft::files
