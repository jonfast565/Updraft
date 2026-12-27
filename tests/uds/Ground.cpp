#include "Ground.h"

#include "support/TestUtil.h"

#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

Ground::Ground()
{
    fs::create_directories(p("theirs/sub"));
    fs::create_directories(p("mine/app"));

    for (const char* f : { "theirs/secret", "theirs/sub/keep", "new" })
    {
        REQUIRE(updraft::test::writeFile(p(f), f));
    }

    ::chmod(p("theirs/secret").c_str(), 0600);
    fs::create_symlink(p("theirs"), p("mine/door"));
    fs::create_symlink(p("theirs/secret"), p("mine/app/file"));

    // as real root everything here would be root's: give it to somebody
    if (::geteuid() == 0)
    {
        for (const auto& e : fs::recursive_directory_iterator(root()))
        {
            REQUIRE(::lchown(e.path().c_str(), 1000, 1000) == 0);
        }
    }

    if (::geteuid() == 0)
    {
        REQUIRE(::lchown(root().c_str(), 1000, 1000) == 0);
    }
}
