// +--------------------------------------------------------------------------------------------------+
// | File:        Ground.h                                                                            |
// | Description: `mine` is the folder people can write, `theirs` what the link leads to.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"

#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>
#include <iterator>

namespace fs = std::filesystem;

// `mine` is the folder people can write, `theirs` what the link leads to.
struct Ground
{
    Ground();

    std::string root() const { return dir.path(); }

    std::string p(const std::string& rel) const { return root() + "/" + rel; }

    static int mode(const std::string& path)
    {
        struct stat st{};

        return ::lstat(path.c_str(), &st) == 0 ? int(st.st_mode & 07777) : -1;
    }

    void untouched() const
    {
        UPDRAFT_COMPARE(std::string(updraft::test::readAll(p("theirs/secret"))), std::string("theirs/secret"));
        UPDRAFT_COMPARE(std::string(updraft::test::readAll(p("theirs/sub/keep"))), std::string("theirs/sub/keep"));
        UPDRAFT_COMPARE(mode(p("theirs/secret")), 0600);
        UPDRAFT_COMPARE(std::distance(fs::directory_iterator(p("theirs")), fs::directory_iterator()),
                        std::ptrdiff_t(2));
    }

    updraft::test::TempDir dir;
};
