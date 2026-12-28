// +--------------------------------------------------------------------------------------------------+
// | File:        Va.h                                                                                |
// | Description: The parts of libva that are used, from the library this computer has.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

// The parts of libva that are used, from the library this computer has.
struct Va
{
#define UPDRAFT_VA(F) \
    F(vaInitialize) F(vaTerminate) F(vaSetErrorCallback) F(vaSetInfoCallback) F(vaMaxNumEntrypoints) F(vaQueryConfigEntrypoints) F(vaGetConfigAttributes) \
    F(vaCreateConfig) F(vaDestroyConfig) F(vaCreateSurfaces) F(vaDestroySurfaces) F(vaCreateContext) F(vaDestroyContext) F(vaCreateBuffer) \
    F(vaDestroyBuffer) F(vaMapBuffer) F(vaUnmapBuffer) F(vaCreateImage) F(vaDestroyImage) F(vaPutImage) F(vaBeginPicture) F(vaRenderPicture) \
    F(vaEndPicture) F(vaSyncSurface)
#define UPDRAFT_VA_FIELD(name) decltype(&::name) name = nullptr;
    UPDRAFT_VA(UPDRAFT_VA_FIELD)
    decltype(&::vaGetDisplayDRM) vaGetDisplayDRM = nullptr;

    static const Va* get() // null: not here
    {
        static const Va va;

        return va.m_all ? &va : nullptr;
    }

private:
    Va();

    template <class F>
    static bool load(void* lib, const char* name, F* to)
    {
        *to = reinterpret_cast<F>(::dlsym(lib, name));

        return *to != nullptr;
    }

    bool m_all = false;
};

} // namespace updraft::desk
