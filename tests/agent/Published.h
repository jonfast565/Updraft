// +--------------------------------------------------------------------------------------------------+
// | File:        Published.h                                                                         |
// | Description: A release package a test made: its file, hash and asset name.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace agenttest
{

struct Published
{
    std::string pkg;
    std::string sha;
    std::string asset;
    std::string path; // the .upkg on disk
};

} // namespace agenttest

using namespace agenttest;
