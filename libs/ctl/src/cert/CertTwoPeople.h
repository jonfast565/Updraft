// +--------------------------------------------------------------------------------------------------+
// | File:        CertTwoPeople.h                                                                     |
// | Description: cert two-people: the commands that need two people.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/TrustChange.h"

// cert two-people: the commands that need two people.
class CertTwoPeople : public TrustChange
{
public:
    using TrustChange::TrustChange;

    int run() const override;
};
