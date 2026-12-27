// +--------------------------------------------------------------------------------------------------+
// | File:        JsonParseOptions.h                                                                  |
// | Description: How strict reading JSON is: how deep it may nest and whether a key may appear       |
// |              twice.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

namespace updraft::base
{

struct JsonParseOptions
{
    int maxDepth = 256;              // nesting of arrays/objects
    bool refuseDuplicateKeys = true; // {"a":1,"a":2} is an error rather than "last one wins"
};

} // namespace updraft::base
