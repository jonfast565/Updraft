// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogText.h                                                                       |
// | Description: Writes catalogue fields into JSON only where they are not empty.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

namespace updraft
{

class CatalogText
{
public:
    // Only what is not as it is by itself.
    static void put(base::Json* o, const char* key, const std::string& value)
    {
        if (!value.empty())
        {
            o->set(key, value);
        }
    }

    static void put(base::Json* o, const char* key, const std::vector<std::string>& value)
    {
        if (!value.empty())
        {
            o->set(key, texts(value));
        }
    }

private:
    static base::Json texts(const std::vector<std::string>& all);
};

} // namespace updraft
