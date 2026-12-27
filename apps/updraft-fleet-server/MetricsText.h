// +--------------------------------------------------------------------------------------------------+
// | File:        MetricsText.h                                                                       |
// | Description: Numbers in the Prometheus text format, one metric at a time: its name and help      |
// |              once, then its samples.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Numbers in the Prometheus text format, one metric at a time: its name and help once, then its samples.
class MetricsText
{
public:
    using Labels = std::vector<std::pair<std::string_view, std::string>>;
    void gauge(std::string_view name, std::string_view help);
    void sample(const Labels& labels, double value);

    const std::string& text() const { return m_text; }

    static std::string escaped(std::string_view labelValue);

private:
    std::string m_name;
    std::string m_text;
};
