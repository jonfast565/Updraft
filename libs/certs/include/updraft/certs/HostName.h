// +--------------------------------------------------------------------------------------------------+
// | File:        HostName.h                                                                          |
// | Description: The name a web server's certificate is for.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Export.h"

#include <string>
#include <string_view>

namespace updraft::certs
{

// The name a web server's certificate is for. Not one of the fleet's own certificates: any that --tls takes.
class UPDRAFT_CERTS_EXPORT HostName
{
public:
    static std::string of(std::string_view pem); // the first whole DNS name; "" when there is none
};

} // namespace updraft::certs
