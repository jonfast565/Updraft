// +--------------------------------------------------------------------------------------------------+
// | File:        Ini.h                                                                               |
// | Description: A plain reference editor of INI files that the real one has to match.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace reference
{

struct Ini
{
    std::vector<std::string> lines;
    std::string eol = std::string("\n");

    static Ini parse(const std::string& raw);

    static bool header(const std::string& line, std::string* name);

    std::pair<int, int> section(const std::string& sec) const;

    int findKey(int b, int e, const std::string& key) const;

    void set(const std::string& sec, const std::string& key, const std::string& val);

    bool remove(const std::string& sec, const std::string& key);

    std::optional<std::string> get(const std::string& sec, const std::string& key) const;
};

} // namespace reference
