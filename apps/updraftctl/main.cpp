// updraftctl — publisher/developer CLI for the Updraft installer scripts (UDS).
//   compile | lint | package | inspect | run | uninstall
#include "CtlMain.h"
#include "updraft/base/Process.h"

int main(int argc, char** argv)
{
    return CtlMain::run(updraft::base::Process::arguments(argc, argv));
}
