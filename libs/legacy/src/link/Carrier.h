// +--------------------------------------------------------------------------------------------------+
// | File:        Carrier.h                                                                           |
// | Description: A way to carry a session's messages to the relay and back.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace updraft::legacy
{

// A way to carry a session's messages to the relay and back. Each has a class of its own, they share the numbered
// messages (LinkMessages), and DeskLink uses the best one that works at the moment.
class Carrier
{
public:
    enum class Turn
    {
        Fine,
        Failed, // no answer; it may come next time
        Over    // the relay has no place for this side any more
    };

    virtual ~Carrier() = default;

    // Before each turn, so that one which can't be used can try to become usable. It may not wait for long.
    virtual void look() {}

    virtual bool usable() const = 0;
    virtual bool stays() const = 0; // its turn() waits for nothing; else the relay may hold it for `hold` milliseconds
    virtual Turn turn(int hold, std::vector<std::string>* in) = 0;
    virtual std::size_t most() const = 0; // bytes that are well in one go

    virtual void took(std::uint64_t) {} // how many milliseconds the last turn needed

    virtual bool goodbye() = 0; // the last messages, and that this side leaves; false: it did not get through
};

} // namespace updraft::legacy
