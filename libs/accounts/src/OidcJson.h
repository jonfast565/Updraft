// +--------------------------------------------------------------------------------------------------+
// | File:        OidcJson.h                                                                          |
// | Description: The shallow parsing limits for the JSON a company's sign-in provider answers with.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/JsonParseOptions.h"

namespace updraft::accounts
{

class OidcJson
{
public:
    static constexpr base::JsonParseOptions kShallow
    {
        12,
        true
    };
};

} // namespace updraft::accounts
