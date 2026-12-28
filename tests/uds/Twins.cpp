#include "Twins.h"

#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/Log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

namespace reference
{

using namespace updraft;

} // namespace reference

void Twins::put(const std::string& p, const std::string& data, int mode)
{
    ::updraft::test::Dir().mkpath(::updraft::test::FileInfo(p).path());

    ::updraft::test::File f(p);

    if (!f.open(::updraft::test::File::WriteOnly))
    {
        ::updraft::test::Log::fatal("cannot build the test tree");
    }

    f.write(data);
    f.close();
    ::chmod(::updraft::test::File::encodeName(p).c_str(), mode_t(mode));
}

void Twins::build(const std::string& r)
{
    put(r + "/f.txt", "hello\n", 0644);
    put(r + "/x.sh", "#!/bin/sh\n", 0755);
    put(r + "/ro.txt", "ro", 0444);
    put(r + "/d/one", "1", 0600);
    put(r + "/d/sub/two", "22", 0640);
    put(r + "/d/.hidden", "h", 0644);
    put(r + "/dest/old", "old", 0644);
    put(r + "/existing.txt", "previous", 0600);
    ::updraft::test::File::link("f.txt", r + "/link-file");
    ::updraft::test::File::link("d", r + "/link-dir");
    ::updraft::test::File::link("nowhere", r + "/dangling");
    ::updraft::test::File::link("d/one", r + "/d/link-in");
}
