// +--------------------------------------------------------------------------------------------------+
// | File:        CertRoot.h                                                                          |
// | Description: cert root NAME: makes the fleet's root certificate and its key.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"

// cert root NAME: makes the fleet's root certificate and its key.
class CertRoot : public CertVerb
{
public:
    using CertVerb::CertVerb;

    int run() const override;
};
