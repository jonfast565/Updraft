// +--------------------------------------------------------------------------------------------------+
// | File:        McpLeftOut.h                                                                        |
// | Description: The endpoints of the console API that no AI client gets a tool for (McpTools), each |
// |              with the reason.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string_view>
#include <vector>

// The endpoints of the console API that no AI client gets a tool for (McpTools), each with the reason. A test says when
// an endpoint is in neither of the two.
class McpLeftOut
{
public:
    struct Line
    {
        std::string_view method;
        std::string_view pattern;
        std::string_view why;
    };

    static const std::vector<Line>& all();
};
