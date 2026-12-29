// +--------------------------------------------------------------------------------------------------+
// | File:        SetupList.h                                                                         |
// | Description: What a plain setup program installs, as it carries it, and as it leaves it beside   |
// |              the uninstaller.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::plain_setup
{

// What a plain setup program installs, as it carries it, and as it leaves it beside the uninstaller.
struct UPDRAFT_PLAIN_SETUP_EXPORT SetupList
{
    struct File
    {
        std::string path; // within the folder: "bin/notes.exe"
        std::int64_t size = 0;
        bool isFolder = false;
    };

    enum class Offer
    {
        Nowhere,
        Menu,
        Path
    };

    static constexpr std::string_view kProgramFiles = "<PROGRAMFILES>"; // a folder may begin with it
    static constexpr std::string_view kFile = "uninstall.json";
    static constexpr std::string_view kRemover = "uninstall.exe";
    static constexpr std::string_view kWork = "~setup";
    static constexpr std::size_t kLongest = 16 * 1024 * 1024;

    std::string id; // the same for every version
    std::string name;
    std::string version;
    std::string publisher;
    std::string system; // of Platforms: "windows-x64"
    std::string folder;
    Offer offer = Offer::Nowhere;
    std::string starts; // which of the files is offered
    std::vector<File> files;

    std::int64_t total() const;
    std::string text() const;
    static std::optional<SetupList> read(std::string_view text, std::string* why); // all of it is checked

    std::string problem() const;                           // "" or what is wrong with it
    static std::string pathProblem(std::string_view path); // of one file, within the folder

private:
    std::string filesProblem() const;
    static std::string nameProblem(std::string_view name);
    static bool isLine(const std::string& text, std::size_t longest); // some text without control characters
};

} // namespace updraft::plain_setup
