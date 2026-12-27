// +--------------------------------------------------------------------------------------------------+
// | File:        HttpCall.h                                                                          |
// | Description: A request in flight. abort() ends it silently: no handler runs afterwards.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"

#include <string>

namespace updraft::io
{

// A request in flight. abort() ends it silently: no handler runs afterwards. In pull mode the body is read from here;
// whatever is still buffered when onDone runs must be read inside onDone (a backend may release it afterwards).
class UPDRAFT_IO_EXPORT HttpCall
{
public:
    virtual ~HttpCall() = default;
    virtual void abort() = 0;
    virtual std::size_t available() const = 0;
    virtual std::string read(std::size_t maxBytes) = 0;
    // After onDone: whether it ended because the server went quiet past the inactivity timeout (a Network error).
    virtual bool timedOut() const = 0;

    // After onDone: whether there was no secure connection, for instance because the certificate is not trusted.
    virtual bool insecure() const { return false; }
};

} // namespace updraft::io
