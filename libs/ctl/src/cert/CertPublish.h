// +--------------------------------------------------------------------------------------------------+
// | File:        CertPublish.h                                                                       |
// | Description: cert publish FILE: sends what came back from the computer with the root.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"

// cert publish FILE: sends what came back from the computer with the root.
class CertPublish : public CertVerb
{
public:
    using CertVerb::CertVerb;

    int run() const override;
};
