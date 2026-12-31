// +--------------------------------------------------------------------------------------------------+
// | File:        NetworkKind.h                                                                       |
// | Description: The networks that have a name: the owner's word, VirtualBox's, and the option that  |
// |              takes the name.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::vm_hosts
{

// The networks that have a name: the owner's word, VirtualBox's, and the option that takes the name.
struct NetworkKind
{
    const char* word;
    const char* nic;
    const char* option;
};

} // namespace updraft::vm_hosts
