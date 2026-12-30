// Updraft for RISC OS 5: the window and the engine in one application of the desktop. Settings, records and private
// copies are in the application's folder. "!RunImage is-version 1.2.0" says whether it runs, before it takes the place
// of the one that asks.
#include "Application.h"
#include "NoRandom.h"

#include <unixlib/local.h>

using namespace updraft;

int __riscosify_control = __RISCOSIFY_NO_PROCESS; // paths are the system's own, never Unix'

int main(int argc, char** argv)
{
    const riscos::Application::Words words(argv + 1, argv + argc);
    int code = 0;

    legacy::NoRandom::install();
    return legacy::Cli::answersVersion(words, &code) ? code : riscos::Application::start(words);
}
