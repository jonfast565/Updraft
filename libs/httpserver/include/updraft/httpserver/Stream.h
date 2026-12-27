// +--------------------------------------------------------------------------------------------------+
// | File:        Stream.h                                                                            |
// | Description: An answer without an end, sent piece by piece (server-sent events).                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"

#include <cstddef>
#include <string>

namespace updraft::http
{

// An answer without an end, sent piece by piece (server-sent events). Any thread; once the client has gone, sending
// does nothing.
class UPDRAFT_HTTPSERVER_EXPORT Stream
{
public:
    virtual ~Stream() = default;
    virtual void send(std::string bytes) = 0;
    virtual void close() = 0; // after what was sent
    virtual bool open() const = 0;
    virtual std::size_t queued() const = 0; // bytes the client has not taken yet
};

} // namespace updraft::http
