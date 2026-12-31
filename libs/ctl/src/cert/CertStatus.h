// +--------------------------------------------------------------------------------------------------+
// | File:        CertStatus.h                                                                        |
// | Description: cert status: who may approve, until when, and which requests wait.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "cert/CertVerb.h"

#include <vector>

// cert status: who may approve, until when, and which requests wait.
class CertStatus : public CertVerb
{
public:
    using CertVerb::CertVerb;

    int run() const override;

private:
    void printReach(std::int64_t serial) const;
    void printWaiting(const std::vector<updraft::certs::Renewal>& requests, const updraft::TrustFile& file) const;
};
