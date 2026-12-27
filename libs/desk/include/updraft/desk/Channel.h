// +--------------------------------------------------------------------------------------------------+
// | File:        Channel.h                                                                           |
// | Description: The end-to-end encrypted channel of the sealed library, under the names screen      |
// |              sharing uses.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sealed/Handshake.h"
#include "updraft/sealed/Hello.h"
#include "updraft/sealed/SecureChannel.h"

namespace updraft::desk
{

using sealed::Handshake;
using sealed::Hello;
using sealed::SecureChannel;

} // namespace updraft::desk
