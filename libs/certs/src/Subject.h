// +--------------------------------------------------------------------------------------------------+
// | File:        Subject.h                                                                           |
// | Description: What a certificate to be issued says: name, key, kind, whether it may issue others  |
// |              and how long it holds.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Issuer.h"

namespace updraft::certs
{

struct Subject
{
    using Kind = Certificate::Kind;

    std::string name;
    std::string key;
    Kind kind;
    bool ca;
    Issuer::Validity validity;
};

} // namespace updraft::certs
