#include "HelpBookWriter.h"

#include "updraft/help_book/ChmProject.h"
#include "updraft/help_book/WebBook.h"
#include "updraft/help_book/WinHelpProject.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

using namespace updraft;

HelpBookWriter::HelpBookWriter(std::filesystem::path from, std::filesystem::path to)
    : m_from(std::move(from)),
      m_to(std::move(to))
{}

bool HelpBookWriter::apple(std::string* why) const
{
    const auto help = book(why);

    return help && write(help_book::WebBook::pages(*help), why) && copyPictures(why);
}

bool HelpBookWriter::chm(std::string* why) const
{
    const auto help = book(why);

    if (!help)
    {
        return false;
    }

    const auto pages = help_book::WebBook::pages(*help);

    return write(pages, why) && write(help_book::ChmProject::files(*help, pages, pictures()), why) && copyPictures(why);
}

bool HelpBookWriter::winHelp(std::string* why) const
{
    const auto help = book(why);

    return help && write(help_book::WinHelpProject::files(*help), why);
}

std::optional<help::HelpBook> HelpBookWriter::book(std::string* why) const
{
    const auto reader = [this](const std::string& file) -> std::optional<std::string>
    {
        std::ifstream in(m_from / file, std::ios::binary);

        return in ? std::optional(std::string(std::istreambuf_iterator<char>(in), {})) : std::nullopt;
    };

    return help::HelpBook::read(reader, why);
}

std::vector<std::string> HelpBookWriter::pictures() const
{
    std::vector<std::string> names;

    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(m_from / "pictures", error))
    {
        if (file.path().extension() == ".png")
        {
            names.push_back(file.path().filename().string());
        }
    }

    std::ranges::sort(names);
    return names;
}

bool HelpBookWriter::write(const std::map<std::string, std::string>& files, std::string* why) const
{
    std::error_code error;

    std::filesystem::create_directories(m_to, error);

    for (const auto& [name, text] : files)
    {
        std::ofstream out(m_to / name, std::ios::binary);
        if (!(out << text).flush())
        {
            *why = "can't write " + (m_to / name).string();

            return false;
        }
    }

    return true;
}

bool HelpBookWriter::copyPictures(std::string* why) const
{
    std::error_code error;

    std::filesystem::create_directories(m_to / "pictures", error);

    for (const std::string& name : pictures())
    {
        if (!std::filesystem::copy_file(m_from / "pictures" / name, m_to / "pictures" / name,
                                        std::filesystem::copy_options::overwrite_existing, error))
        {
            *why = "can't copy " + name + ": " + error.message();

            return false;
        }
    }

    return true;
}
