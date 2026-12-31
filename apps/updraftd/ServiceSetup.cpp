#include "ServiceSetup.h"
#ifdef _WIN32
#include "ScmServiceSetup.h"
#else
#include "FileServiceSetup.h"
#endif

using namespace updraft;
using namespace updraft::agent;

const ServiceSetup& ServiceSetup::here()
{
#ifdef _WIN32
    static const ScmServiceSetup setup;
#else
    static const FileServiceSetup setup;
#endif

    return setup;
}
