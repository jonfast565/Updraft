// +--------------------------------------------------------------------------------------------------+
// | File:        CertShow.h                                                                          |
// | Description: cert show FILE: a certificate, a request or a trust file.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"

// cert show FILE: a certificate, a request or a trust file.
class CertShow : public CertVerb
{
public:
    using CertVerb::CertVerb;

    int run() const override;
};
