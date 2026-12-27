#pragma once
#include <filesystem>
#include <map>
#include <string>

namespace conventions {

// The decisions people made where the tool can't: tools/conventions/conventions.json.
struct Settings {
    using Table = std::map<std::string, std::string>;

    Table keepApart;     // source file -> why its methods are not with the rest of their class
    Table sharedHelpers; // source file -> the class for helpers that several of its classes use
    Table newNames;      // "file:Type" -> the name it gets
    Table stayFree;      // "file:function" -> why it is no member

    static Settings load(const std::filesystem::path &file);
};

} // namespace conventions
