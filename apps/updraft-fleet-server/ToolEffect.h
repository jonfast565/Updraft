// +--------------------------------------------------------------------------------------------------+
// | File:        ToolEffect.h                                                                        |
// | Description: What an MCP tool does to the fleet: reads, changes, destroys, or changes nothing    |
// |              more when repeated.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
enum class ToolEffect
{
    Reads,
    Changes,
    Destroys,
    Again
}; // Again: a change that does nothing more the second time
