// +--------------------------------------------------------------------------------------------------+
// | File:        CertAllow.h                                                                         |
// | Description: cert allow ID: changes what an account may do, and where.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert allow ID: changes what an account may do, and where.
class CertAllow : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
