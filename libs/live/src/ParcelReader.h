// +--------------------------------------------------------------------------------------------------+
// | File:        ParcelReader.h                                                                      |
// | Description: Reads the numbers, words and messages of a live channel parcel.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/live/Parcel.h"

namespace updraft::live
{

class ParcelReader
{
public:
    static bool number(const base::Json& v, std::uint64_t* out);

    static bool messages(const base::Json& v, Parcel* p);

    static bool word(const base::Json& v, std::string* out);
};

} // namespace updraft::live
