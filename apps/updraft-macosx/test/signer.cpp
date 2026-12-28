#include "../src/MacOSXHost.h"
#include "Authenticode.h"

#include <cstdio>
#include <cstdlib>

// signer FILE SUBJECT FOLDER [SECONDS]: what legacy::Authenticode says, with the lists of authorities in FOLDER, at
// that time.
int main(int argc, char** argv)
{
    using namespace updraft;

    struct Host : macosx::MacOSXHost
    {
        long long seconds = 0;

        base::TimePoint now() const override
        {
            return seconds ? base::TimePoint(
                                 std::chrono::duration_cast<base::TimePoint::duration>(std::chrono::seconds(seconds)))
                           : base::Time::now();
        }
    } host;

    if (argc < 4)
    {
        return 2;
    }

    if (argc > 4)
    {
        host.seconds = std::atoll(argv[4]);
    }

    const std::string why = legacy::Authenticode(host, argv[3]).problem(argv[1], argv[2]);

    std::puts(why.empty() ? "good" : why.c_str());
    return why.empty() ? 0 : 1;
}
