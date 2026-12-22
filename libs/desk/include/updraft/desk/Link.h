#pragma once
#include "updraft/desk/Export.h"

#include <cstddef>
#include <functional>
#include <string>

namespace updraft::desk {

// One side's connection to the other through the relay: whole messages, in order. Callbacks run on the link's own
// thread, one at a time. libs/desk_net has the WebSocket one.
class UPDRAFT_DESK_EXPORT Link {
public:
    struct Events {
        std::function<void()> opened;
        std::function<void(std::string message)> received;
        std::function<void(std::string reason)> closed;   // once, also when it never opened; not after close()
    };
    virtual ~Link() = default;
    virtual void open(Events events) = 0;
    virtual void send(std::string message) = 0;   // any thread
    virtual std::size_t queued() const = 0;       // bytes handed to send() and not yet to the network
    // Any thread; sends what is queued first, briefly. No callback runs once it has returned (called from one, that one ends).
    virtual void close() = 0;
};

} // namespace updraft::desk
