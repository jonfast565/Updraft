// +--------------------------------------------------------------------------------------------------+
// | File:        QueueRecord.h                                                                       |
// | Description: What a machine reports of its file operations.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/files/FileBook.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/model/Trust.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// What a machine reports of its file operations. The server sees how many there are, how far they are in all and how it
// stands with each command; which files they are can be read only by people who may look at them anyway.
class UPDRAFT_FLEET_EXPORT QueueRecord
{
public:
    static constexpr std::size_t kListed = 200;

    // The whole report; `readers`: the keys of those people.
    static base::Json make(const std::vector<files::FileBook::Row>& rows, const std::string& machine,
                           const std::vector<std::string>& readers, const MachineLetter::Sign& sign,
                           const SealedLetter::Seed& seed, base::TimePoint now);

    static base::Json open(const std::vector<files::FileBook::Row>& rows); // what the server may see
    // For readers: {at, operations: [files::Listed]}
    static base::Json letter(std::vector<files::FileBook::Row> rows, base::TimePoint now);
    static std::vector<std::string> readers(const Trust& trust, base::TimePoint now);
};

} // namespace updraft::fleet
