// updraft-setup: installer / uninstaller front-end. Silent (/S) runs need no display; otherwise the wizard is shown.
// With a package appended to this executable (updraftctl sfx) it is a single-file installer.
#include "SetupMain.h"

int main(int argc, char** argv)
{
    return SetupMain(argc, argv).run();
}
