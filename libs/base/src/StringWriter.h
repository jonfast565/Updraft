// +--------------------------------------------------------------------------------------------------+
// | File:        StringWriter.h                                                                      |
// | Description: pugixml's output as a string, without its stream functions (cmake/ports/pugixml     |
// |              leaves them out on Windows).                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <pugixml.hpp>
#include <string>

namespace updraft::base
{

// pugixml's output as a string, without its stream functions (cmake/ports/pugixml leaves them out on Windows).
struct StringWriter final : pugi::xml_writer
{
    std::string text;

    void write(const void* data, std::size_t size) override { text.append(static_cast<const char*>(data), size); }
};

} // namespace updraft::base
