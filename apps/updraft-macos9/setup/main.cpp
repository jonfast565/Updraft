// Updraft Installer: puts the client for System 6 to Mac OS 9 on a Mac, from the package at the end of its own file
// (legacy::InstallerBox), and takes it away again.
#include "InstallerProgram.h"
#include "Mac9Files.h"
#include "NoRandom.h"

using namespace updraft::macos9;

int main()
{
    const std::string self = Mac9Files::programPath(); // before another file is opened

    InstallerProgram::start();
    updraft::legacy::NoRandom::install(); // before the first check sum
    Mac9Files::useLocalTime();
    InstallerProgram(self).run();
    return 0;
}
