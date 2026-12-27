// updraft-client: check | install PRODUCT | install-all | status. launchd starts it as root now and then, and the
// window (Updraft.app) with an administrator's password. Settings, records and private copies are in the program's
// folder,
// /Library/Application Support/Updraft, which only root can change; status.ini there is what the window shows.
#include "MacClient.h"
#include "NoRandom.h"

int main(int argc, char** argv)
{
    updraft::legacy::NoRandom::install();
    return MacClient::run(MacClient::Words(argv + 1, argv + argc));
}
