// +--------------------------------------------------------------------------------------------------+
// | File:        Named.h                                                                             |
// | Description: An id that is stored and the text that is shown for it, for a fixed list in the     |
// |              IDE.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::ide_ui
{

struct Named
{
    const char* id;
    const char* text;
};

} // namespace updraft::ide_ui
