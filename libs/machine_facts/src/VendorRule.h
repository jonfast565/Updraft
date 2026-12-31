// +--------------------------------------------------------------------------------------------------+
// | File:        VendorRule.h                                                                        |
// | Description: Substrings of a computer's DMI vendor and product names that show which hypervisor  |
// |              it runs in.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::agent
{

struct VendorRule
{
    const char* vendor;
    const char* product;
    const char* hypervisor;
}; // substrings of DMI sys_vendor / product_name

} // namespace updraft::agent
