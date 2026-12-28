#include "GlImport.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <dlfcn.h>
#include <drm_fourcc.h>

#include <algorithm>
#include <utility>
#include <type_traits>

namespace updraft::desk
{

class GlImport::Impl
{
public:
    ~Impl()
    {
        if (m_display == EGL_NO_DISPLAY)
        {
            return;
        }

        eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);

        if (m_context != EGL_NO_CONTEXT)
        {
            eglDestroyContext(m_display, m_context);
        }

        eglTerminate(m_display);
    }

    bool open(std::string* why)
    {
        const auto fail = [why](const char* what)
        {
            *why = std::string("unsupported: ") + what;

            return false;
        };

        void *egl = ::dlopen("libEGL.so.1", RTLD_NOW), *gl = ::dlopen("libGLESv2.so.2", RTLD_NOW);
        if (!egl || !gl || !load(egl, gl))
        {
            return fail("this graphics card's picture needs libEGL and libGLESv2, which are not installed");
        }

        const auto platform =
            reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));

        m_display = platform ? platform(EGL_PLATFORM_SURFACELESS_MESA, nullptr, nullptr) : EGL_NO_DISPLAY;

        if (m_display == EGL_NO_DISPLAY)
        {
            m_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        }

        if (m_display == EGL_NO_DISPLAY || !eglInitialize(m_display, nullptr, nullptr))
        {
            return fail("the graphics driver did not start");
        }

        eglBindAPI(EGL_OPENGL_ES_API);

        const EGLint attributes[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };

        m_context = eglCreateContext(m_display, EGLConfig(nullptr), EGL_NO_CONTEXT, attributes);

        if (m_context == EGL_NO_CONTEXT || !eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_context))
        {
            return fail("the graphics driver can't work without a window");
        }

        createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
        destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
        imageTarget =
            reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));

        if (!createImage || !destroyImage || !imageTarget)
        {
            return fail("the graphics driver can't take the screen's picture");
        }

        return program() || fail("the graphics driver can't draw it");
    }

    // The picture becomes a texture, is drawn once, and read back: that way any layout and colour form ends as plain
    // rows.
    std::shared_ptr<Picture> read(const Source& s, std::string* why)
    {
        const std::vector<EGLint> lints = attributes(s);
        const EGLImageKHR image = createImage(m_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, lints.data());

        if (image == EGL_NO_IMAGE_KHR)
        {
            *why = "the graphics driver did not take the screen's picture";

            return nullptr;
        }

        GLuint textures[2] = {};
        GLuint frame = 0;

        glGenTextures(2, textures);
        glBindTexture(GL_TEXTURE_2D, textures[1]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s.width, s.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &frame);
        glBindFramebuffer(GL_FRAMEBUFFER, frame);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, textures[0]);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        imageTarget(GL_TEXTURE_EXTERNAL_OES, image);
        glViewport(0, 0, s.width, s.height);

        static constexpr GLfloat corners[] = { -1, -1, 1, -1, -1, 1, 1, 1 };

        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
        glEnableVertexAttribArray(0);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        auto out = std::make_shared<Picture>(s.width, s.height);

        glPixelStorei(GL_PACK_ALIGNMENT, 1);

        std::vector<std::uint8_t> row(std::size_t(s.width) * 4 * std::size_t(s.height));

        glReadPixels(0, 0, s.width, s.height, GL_RGBA, GL_UNSIGNED_BYTE, row.data());

        const bool ok = glGetError() == GL_NO_ERROR;

        glDeleteFramebuffers(1, &frame);
        glDeleteTextures(2, textures);
        destroyImage(m_display, image);

        if (!ok)
        {
            *why = "the graphics driver could not read the screen's picture";

            return nullptr;
        }

        for (int y = 0; y < s.height; ++y)
        {
            std::copy_n(row.data() + std::size_t(y) * std::size_t(s.width) * 4, std::size_t(s.width) * 4,
                        out->data() + std::ptrdiff_t(y) * out->stride());
        }

        return out; // the shader already put blue first
    }

private:
    static std::vector<EGLint> attributes(const Source& s)
    {
        static constexpr EGLint kFd[] =
        {
            EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE3_FD_EXT
        };

        static constexpr EGLint kOffset[] =
        {
            EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT,
            EGL_DMA_BUF_PLANE3_OFFSET_EXT
        };

        static constexpr EGLint kPitch[] =
        {
            EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT,
            EGL_DMA_BUF_PLANE3_PITCH_EXT
        };

        static constexpr EGLint kLow[] =
        {
            EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT,
            EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT
        };

        static constexpr EGLint kHigh[] =
        {
            EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT,
            EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT
        };

        std::vector<EGLint> lints
        {
            EGL_WIDTH, s.width, EGL_HEIGHT, s.height, EGL_LINUX_DRM_FOURCC_EXT, EGLint(s.format)
        };

        for (std::size_t i = 0; i < s.planes.size() && i < 4; ++i)
        {
            lints.insert(lints.end(),
            {
                kFd[i], s.planes[i].fd, kOffset[i], EGLint(s.planes[i].offset), kPitch[i], EGLint(s.planes[i].pitch)
            });

            if (s.modifier != DRM_FORMAT_MOD_INVALID)
            {
                lints.insert(lints.end(),
                             { kLow[i], EGLint(s.modifier & 0xFFFFFFFF), kHigh[i], EGLint(s.modifier >> 32) });
            }
        }

        lints.push_back(EGL_NONE);
        return lints;
    }

    bool program()
    {
        const char* corner =
            "attribute vec2 at; varying vec2 where; void main() { where = at * 0.5 + 0.5; gl_Position = vec4(at, 0.0, 1.0); }";
        const char* colour =
            "#extension GL_OES_EGL_image_external : require\nprecision mediump float; varying highp vec2 where; uniform samplerExternalOES screen;"
            "void main() { gl_FragColor = texture2D(screen, where).bgra; }";
        const GLuint gLuint = glCreateProgram();

        for (const auto& [kind, text] :
             { std::pair{ GLenum(GL_VERTEX_SHADER), corner }, { GLenum(GL_FRAGMENT_SHADER), colour } })
        {
            const GLuint luint = glCreateShader(kind);

            glShaderSource(luint, 1, &text, nullptr);
            glCompileShader(luint);
            glAttachShader(gLuint, luint);
        }

        glBindAttribLocation(gLuint, 0, "at");
        glLinkProgram(gLuint);

        GLint ok = 0;

        glGetProgramiv(gLuint, GL_LINK_STATUS, &ok);
        glUseProgram(gLuint);
        return ok != 0;
    }

    bool load(void* egl, void* gl)
    {
        bool all = true;

        const auto get = [&all](void* from, const char* name, auto* to)
        {
            *to = reinterpret_cast<std::remove_pointer_t<decltype(to)>>(::dlsym(from, name));

            all = all && *to;
        };
#define E(name) get(egl, #name, &name)
#define G(name) get(gl, #name, &name)

        E(eglGetProcAddress);
        E(eglGetDisplay);
        E(eglInitialize);
        E(eglTerminate);
        E(eglBindAPI);
        E(eglCreateContext);
        E(eglDestroyContext);
        E(eglMakeCurrent);
        G(glGenTextures);
        G(glDeleteTextures);
        G(glBindTexture);
        G(glTexImage2D);
        G(glTexParameteri);
        G(glGenFramebuffers);
        G(glDeleteFramebuffers);
        G(glBindFramebuffer);
        G(glFramebufferTexture2D);
        G(glViewport);
        G(glVertexAttribPointer);
        G(glEnableVertexAttribArray);
        G(glDrawArrays);
        G(glPixelStorei);
        G(glReadPixels);
        G(glGetError);
        G(glCreateProgram);
        G(glCreateShader);
        G(glShaderSource);
        G(glCompileShader);
        G(glAttachShader);
        G(glBindAttribLocation);
        G(glLinkProgram);
        G(glGetProgramiv);
        G(glUseProgram);
#undef E
#undef G
        return all;
    }

    // The functions by their own names, found at run time. They hide the headers' declarations, which would have to be
    // linked.
#define F(name) decltype(&::name) name = nullptr
    F(eglGetProcAddress);
    F(eglGetDisplay);
    F(eglInitialize);
    F(eglTerminate);
    F(eglBindAPI);
    F(eglCreateContext);
    F(eglDestroyContext);
    F(eglMakeCurrent);
    F(glGenTextures);
    F(glDeleteTextures);
    F(glBindTexture);
    F(glTexImage2D);
    F(glTexParameteri);
    F(glGenFramebuffers);
    F(glDeleteFramebuffers);
    F(glBindFramebuffer);
    F(glFramebufferTexture2D);
    F(glViewport);
    F(glVertexAttribPointer);
    F(glEnableVertexAttribArray);
    F(glDrawArrays);
    F(glPixelStorei);
    F(glReadPixels);
    F(glGetError);
    F(glCreateProgram);
    F(glCreateShader);
    F(glShaderSource);
    F(glCompileShader);
    F(glAttachShader);
    F(glBindAttribLocation);
    F(glLinkProgram);
    F(glGetProgramiv);
    F(glUseProgram);
#undef F
    PFNEGLCREATEIMAGEKHRPROC createImage = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroyImage = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC imageTarget = nullptr;
    EGLDisplay m_display = EGL_NO_DISPLAY;
    EGLContext m_context = EGL_NO_CONTEXT;
};

GlImport::GlImport()
    : d(std::make_unique<Impl>())
{}

GlImport::~GlImport() = default;

std::unique_ptr<GlImport> GlImport::make(std::string* why)
{
    std::unique_ptr<GlImport> import(new GlImport);

    return import->d->open(why) ? std::move(import) : nullptr;
}

std::shared_ptr<Picture> GlImport::read(const Source& s, std::string* why)
{
    return d->read(s, why);
}

} // namespace updraft::desk
