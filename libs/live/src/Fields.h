// +--------------------------------------------------------------------------------------------------+
// | File:        Fields.h                                                                            |
// | Description: Reads and writes the topics and transports in live channel messages.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Hello.h"
#include "updraft/live/Transport.h"

namespace updraft::live
{

class Fields
{
public:
    static bool topics(const base::Json& v, Topics* out);

    // Names it does not know are left out: a newer other side may have more.
    static bool transports(const base::Json& v, std::vector<Transport>* out);

    static base::Json of(const Topics& t);

    static base::Json of(const std::vector<Transport>& t);

    static bool plain(std::string_view s, std::size_t min, std::size_t max);
};

} // namespace updraft::live
