// +--------------------------------------------------------------------------------------------------+
// | File:        FileList.h                                                                          |
// | Description: The files of what was found, as an installer that needs no .upkg takes them:        |
// |              nothing is copied, and links stay links.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/PackedFile.h"
#include "updraft/packager/Finding.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace updraft::packager
{

// The files of what was found, as an installer that needs no .upkg takes them: nothing is copied, and links stay links.
class FileList
{
public:
    explicit FileList(std::function<bool()> cancelled)
        : m_cancelled(std::move(cancelled))
    {}

    std::string read(const Finding& found); // "" or why not

    const std::vector<installers::PackedFile>& files() const { return m_files; }

private:
    std::string readFolder(const std::filesystem::path& folder);
    std::string add(const std::filesystem::directory_entry& entry, const std::string& path);
    std::string addLink(const std::filesystem::path& link, const std::string& path);
    std::string addFile(const std::filesystem::path& file, const std::string& path, bool isProgram);

    std::function<bool()> m_cancelled;
    std::filesystem::path m_root;
    std::vector<installers::PackedFile> m_files;
};

} // namespace updraft::packager
