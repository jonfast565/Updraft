#include "Va.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

Va::Va()
{
    void *lib = ::dlopen("libva.so.2", RTLD_NOW), *drm = ::dlopen("libva-drm.so.2", RTLD_NOW); // stay loaded

    if (!lib || !drm)
    {
        return;
    }

    m_all = true;
#define UPDRAFT_VA_LOAD(name) m_all = load(lib, #name, &name) && m_all;
    UPDRAFT_VA(UPDRAFT_VA_LOAD)
    m_all = load(drm, "vaGetDisplayDRM", &vaGetDisplayDRM) && m_all;
}

} // namespace updraft::desk
