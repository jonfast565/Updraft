// +--------------------------------------------------------------------------------------------------+
// | File:        FactSource.h                                                                        |
// | Description: What only the operating system can say of this machine.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/BootMark.h"
#include "updraft/machine_facts/DiskCollector.h"
#include "updraft/machine_facts/GuestProbe.h"
#include "updraft/machine_facts/NetworkCard.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "updraft/model/ComputerDetails.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// What only the operating system can say of this machine. Each has a class of its own, in a file that is built there
// and nowhere else; FactSource::here() is the one place that chooses.
class FactSource
{
public:
    FactSource() = default;
    FactSource(const FactSource&) = delete;
    FactSource& operator=(const FactSource&) = delete;
    virtual ~FactSource() = default;

    static const FactSource& here();

    virtual BootMark boot() const = 0;
    virtual std::vector<NetworkCard> cards() const = 0; // as found: NetworkCard::usable picks

    virtual GuestProbe::Facts guest() const { return {}; }

    virtual Posture posture(const PostureCollector::Cancelled& cancelled) const = 0;
    virtual DiskReport disks(const DiskCollector::Cancelled& cancelled) const = 0;

    virtual void board(ComputerDetails*) const {} // maker, model, serial number, processor

    virtual std::string signedIn() const = 0; // who sits at it: the name of the account, "" = nobody

protected:
    static std::string macText(const unsigned char* six);
    static std::string addressText(const void* four); // IPv4, as it is on the wire
};

} // namespace updraft::agent
