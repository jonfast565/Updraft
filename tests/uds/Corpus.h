// +--------------------------------------------------------------------------------------------------+
// | File:        Corpus.h                                                                            |
// | Description: The records and the file contents they refer to.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::test::corpus
{

using base::Json;

// The records and the file contents they refer to.
struct Corpus
{
    std::map<std::string, std::string> blobs;
    std::vector<Json> records;
};

} // namespace updraft::test::corpus
