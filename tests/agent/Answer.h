// +--------------------------------------------------------------------------------------------------+
// | File:        Answer.h                                                                            |
// | Description: The status and JSON body a test gets back from the fleet server.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

using namespace updraft;

struct Answer
{
    int status = 0;
    base::Json body;
};
