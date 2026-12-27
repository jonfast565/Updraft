#include "SourceFile.h"

#include "ItemParser.h"

#include <filesystem>

namespace conventions {

SourceFile::SourceFile(std::string path, std::string text) : m_path(std::move(path)), m_text(std::move(text))
{
    ItemParser parser(m_text);
    m_items = parser.read();
    m_problem = parser.problem();
}

std::string SourceFile::stem() const
{
    return std::filesystem::path(m_path).stem().string();
}

std::string SourceFile::folder() const
{
    return std::filesystem::path(m_path).parent_path().string();
}

} // namespace conventions
