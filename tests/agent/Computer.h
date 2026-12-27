// +--------------------------------------------------------------------------------------------------+
// | File:        Computer.h                                                                          |
// | Description: A computer that is a table: a thing's name and its value.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <functional>
#include <map>
#include <string>

// A computer that is a table: a thing's name and its value.
struct Computer
{
    std::map<std::string, std::string> has;
    std::string trouble;                // why a change fails; it does nothing then
    bool blind = false;                 // nothing can be read just now
    bool ignores = false;               // changes seem to work and do nothing
    std::function<void()> beforeChange; // a crash, or somebody looking at the disk
    int changes = 0;
};
