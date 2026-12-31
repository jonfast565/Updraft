// +--------------------------------------------------------------------------------------------------+
// | File:        CertRequest.h                                                                       |
// | Description: cert request ID: makes a key and asks for its certificate.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"

#include <optional>
#include <string>

// cert request ID: makes a key and asks for its certificate.
class CertRequest : public CertVerb
{
public:
    using CertVerb::CertVerb;

    int run() const override;

private:
    std::optional<std::string> ownKey(std::string* why) const;
};
