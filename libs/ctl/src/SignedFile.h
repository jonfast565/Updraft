// +--------------------------------------------------------------------------------------------------+
// | File:        SignedFile.h                                                                        |
// | Description: What a signed file is, by what is in it, and whether its content makes sense.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/DocumentKind.h"

#include <cstdlib>
#include <functional>
#include <string>

using namespace updraft;

// What a signed file is, by what is in it, and whether its content makes sense. "" or why not.
struct SignedFile
{
    DocumentKind kind;
    const char* right;
    std::function<std::string(const std::string&, std::string* said)> read;
};
