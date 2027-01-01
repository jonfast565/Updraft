// +--------------------------------------------------------------------------------------------------+
// | File:        FileQueueVerb.h                                                                     |
// | Description: updraftctl fleet file-queue: the operations with files of one machine, as it said   |
// |              last.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"
#include "updraft/base/Json.h"
#include "updraft/files/Listed.h"

#include <optional>
#include <string>

// updraftctl fleet file-queue: the operations with files of one machine, as it said last. Only a person who may send
// files can read which ones they are.
class FileQueueVerb : public FleetVerb
{
public:
    using FleetVerb::FleetVerb;

    int run() const override;

private:
    std::optional<updraft::base::Json> opened(const std::string& machine, const updraft::base::Json& told,
                                              std::string* why) const;
    static void print(const updraft::files::Listed& one);
};
