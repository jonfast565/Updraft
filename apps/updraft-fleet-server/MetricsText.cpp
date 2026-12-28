#include "MetricsText.h"

#include <cstddef>
#include <cstdio>

void MetricsText::gauge(std::string_view name, std::string_view help)
{
    m_name = name;
    m_text += "# HELP " + m_name + " " + std::string(help) + "\n# TYPE " + m_name + " gauge\n";
}

void MetricsText::sample(const Labels& labels, double value)
{
    m_text += m_name;

    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        m_text += (i ? "," : "{") + std::string(labels[i].first) + "=\"" + escaped(labels[i].second) + "\"";
    }

    char number[40];

    std::snprintf(number, sizeof number, "%.0f", value); // everything here is a whole number
    m_text += (labels.empty() ? " " : "} ") + std::string(number) + "\n";
}

std::string MetricsText::escaped(std::string_view v)
{
    std::string out;

    for (const char c : v)
    {
        if (c == '\\' || c == '"')
        {
            out += '\\';
        }

        if (c == '\n')
        {
            out += "\\n";
        }
        else if (static_cast<unsigned char>(c) >= 0x20)
        {
            out += c;
        }
    }

    return out;
}
