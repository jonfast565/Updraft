// +--------------------------------------------------------------------------------------------------+
// | File:        AuditVerb.h                                                                         |
// | Description: updraftctl fleet audit: the newest entries of the server's own record, or with      |
// |              --after N everything since entry N.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"
#include "updraft/fleet/AuditPage.h"

// updraftctl fleet audit: the newest entries of the server's own record, or with --after N everything since entry N.
class AuditVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

private:
    void printPage(const updraft::fleet::AuditPage& page) const;
    static void printEntry(const updraft::fleet::AuditEntry& e);
    void sayRange(const updraft::fleet::AuditPage& p) const; // what it does not hold: entries the server aged out
};
