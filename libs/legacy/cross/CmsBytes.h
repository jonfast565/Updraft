// +--------------------------------------------------------------------------------------------------+
// | File:        CmsBytes.h                                                                          |
// | Description: The bytes of a string as the type Mbed TLS takes.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <mbedtls/asn1.h>
#include <mbedtls/oid.h>
#include <string_view>

namespace updraft::legacy
{

class CmsBytes
{
public:
    static const unsigned char* bytes(std::string_view s) { return reinterpret_cast<const unsigned char*>(s.data()); }
};

} // namespace updraft::legacy
