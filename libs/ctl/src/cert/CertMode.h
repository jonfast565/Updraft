// +--------------------------------------------------------------------------------------------------+
// | File:        CertMode.h                                                                          |
// | Description: cert mode: how much needs a person, as a starting point.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert mode: how much needs a person, as a starting point.
class CertMode : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
