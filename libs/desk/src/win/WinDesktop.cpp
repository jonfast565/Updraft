// Windows: Desktop Duplication for the screen, SendInput for the mouse and keyboard. The UAC prompt, the login window and a locked screen are on
// other desktops. In a person's own session this neither captures nor controls them; for the agent's helper, which runs as the system, it follows
// whichever is on the screen (InputDesktop).
#include "Com.h"
#include "PointerTeller.h"

#include "updraft/base/Text.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/KeyMap.h"
#include "updraft/desk/Pixels.h"
#include "updraft/desk/PointerPack.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <future>
#include <mutex>
#include <optional>
#include <thread>

namespace updraft::desk
{

namespace
{

// The desktop that is on the screen now, for the thread that asks: pictures and input go to the one a thread is on.
class InputDesktop
{
public:
    static bool follow()
    {
        thread_local InputDesktop mine;
        const HDESK d = OpenInputDesktop(0, FALSE, GENERIC_ALL);

        if (!d)
        {
            return false;
        }

        std::wstring name = nameOf(d);

        if (mine.m_desk && name == mine.m_name)
        {
            CloseDesktop(d);
            return true;
        }

        if (!SetThreadDesktop(d))
        {
            CloseDesktop(d);
            return false;
        }

        if (mine.m_desk)
        {
            CloseDesktop(mine.m_desk);
        }

        mine.m_desk = d;
        mine.m_name = std::move(name);
        return true;
    }

    // Whether this thread is on the desktop at the screen.
    static bool followed()
    {
        const HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);

        if (!d)
        {
            return false;
        }

        const std::wstring name = nameOf(d);
        CloseDesktop(d);
        return name == nameOf(GetThreadDesktop(GetCurrentThreadId()));
    }

    static std::wstring nameOf(HDESK d)
    {
        wchar_t name[64] = {};
        DWORD size = 0;
        return GetUserObjectInformationW(d, UOI_NAME, name, sizeof name, &size) ? std::wstring(name) : std::wstring();
    }

private:
    HDESK m_desk = nullptr; // a thread's last one stays open: it may not be closed while the thread is on it
    std::wstring m_name;
};

struct Output
{
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput1> output;
    DXGI_OUTPUT_DESC desc{};

    // Every monitor that is part of the desktop, in the system's order.
    static std::vector<Output> all()
    {
        std::vector<Output> out;
        ComPtr<IDXGIFactory1> factory;

        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        {
            return out;
        }

        ComPtr<IDXGIAdapter1> adapter;
        for (UINT a = 0; factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++a)
        {
            ComPtr<IDXGIOutput> raw;
            for (UINT i = 0; adapter->EnumOutputs(i, raw.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i)
            {
                Output o;
                o.adapter = adapter;

                if (FAILED(raw.As(&o.output)) || FAILED(raw->GetDesc(&o.desc)) || !o.desc.AttachedToDesktop)
                {
                    continue;
                }

                out.push_back(o);
            }
        }

        return out;
    }

    int width() const { return int(desc.DesktopCoordinates.right - desc.DesktopCoordinates.left); }

    int height() const { return int(desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top); }
};

// One monitor's duplication: gets pictures until the desktop changes under it.
class Duplication
{
public:
    bool begin(const Output& o)
    {
        m_output = o;

        if (FAILED(D3D11CreateDevice(o.adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                     D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &m_device,
                                     nullptr, &m_context)))
        {
            return false;
        }

        if (FAILED(o.output->DuplicateOutput(m_device.Get(), &m_dup)))
        {
            return false;
        }

        m_base = std::make_shared<Picture>(o.width(), o.height());
        m_first = true;
        return true;
    }

    enum class Got
    {
        Picture,
        Nothing,
        Lost
    };

    // With `apart` the pointer goes there, and is not drawn in.
    Got next(Frame* out, UINT waitMs, PointerTeller& apart)
    {
        DXGI_OUTDUPL_FRAME_INFO info{};
        ComPtr<IDXGIResource> resource;
        const HRESULT r = m_dup->AcquireNextFrame(waitMs, &info, &resource);

        if (r == DXGI_ERROR_WAIT_TIMEOUT)
        {
            return Got::Nothing;
        }

        if (FAILED(r))
        {
            return Got::Lost;
        }

        const auto captured = Clock::now();
        std::vector<Rect> dirty;
        const bool pointer = info.LastMouseUpdateTime.QuadPart != 0;
        const Rect before = pointerRect();

        if (pointer)
        {
            readPointer(info);
        }

        bool ok = true, screen = false;

        if (info.LastPresentTime.QuadPart != 0 || m_first)
        {
            dirty = changes(info);
            ok = copy(resource.Get(), dirty);
            screen = ok;
        }

        m_dup->ReleaseFrame();

        if (!ok)
        {
            return Got::Lost;
        }

        if (apart && pointer)
        {
            apart.tell(m_pointerShown, m_pointerX + m_hotX, m_pointerY + m_hotY, m_output.width(), m_output.height(),
                       std::exchange(m_look, nullptr));
        }

        if (!screen && (apart || !pointer))
        {
            return Got::Nothing;
        }

        const bool all = m_first || (screen && dirty.empty());
        m_first = false;
        auto picture = std::make_shared<Picture>(*m_base);

        if (m_pointerShown && !apart)
        {
            Pixels::drawPointer(picture.get(), m_pointer, m_pointerX, m_pointerY);
        }

        out->image = std::move(picture);
        out->captured = captured;
        out->dirty.clear();

        if (all)
        {
            return Got::Picture;
        }

        out->dirty = std::move(dirty);

        if (apart)
        {
            return Got::Picture;
        }

        out->dirty.push_back(before);
        out->dirty.push_back(pointerRect());
        return Got::Picture;
    }

private:
    bool rotated() const
    {
        return m_output.desc.Rotation != DXGI_MODE_ROTATION_IDENTITY &&
               m_output.desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED;
    }

    Rect pointerRect() const
    {
        return m_pointerShown ? Rect{ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height } : Rect{};
    }

    // What changed since the last picture; empty when it is not known (then everything may have).
    std::vector<Rect> changes(const DXGI_OUTDUPL_FRAME_INFO& info) const
    {
        std::vector<Rect> out;

        if (m_first || rotated() || info.TotalMetadataBufferSize == 0)
        {
            return out;
        }

        std::vector<std::uint8_t> buffer(info.TotalMetadataBufferSize);
        UINT size = 0;
        auto* moves = reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT*>(buffer.data());

        if (FAILED(m_dup->GetFrameMoveRects(UINT(buffer.size()), moves, &size)))
        {
            return {};
        }

        const auto add = [&out](const RECT& r)
        {
            out.push_back({ int(r.left), int(r.top), int(r.right - r.left), int(r.bottom - r.top) });
        };

        for (UINT i = 0; i < size / sizeof *moves; ++i)
        {
            add(moves[i].DestinationRect);
        }

        auto* rects = reinterpret_cast<RECT*>(buffer.data());

        if (FAILED(m_dup->GetFrameDirtyRects(UINT(buffer.size()), rects, &size)))
        {
            return {};
        }

        for (UINT i = 0; i < size / sizeof *rects; ++i)
        {
            add(rects[i]);
        }

        return out;
    }

    bool copy(IDXGIResource* resource, const std::vector<Rect>& dirty)
    {
        ComPtr<ID3D11Texture2D> texture;

        if (!resource || FAILED(resource->QueryInterface(IID_PPV_ARGS(&texture))))
        {
            return false;
        }

        D3D11_TEXTURE2D_DESC d{};
        texture->GetDesc(&d);

        if (!m_staging)
        {
            D3D11_TEXTURE2D_DESC s = d;
            s.Usage = D3D11_USAGE_STAGING;
            s.BindFlags = 0;
            s.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            s.MiscFlags = 0;

            if (d.Format != DXGI_FORMAT_B8G8R8A8_UNORM || FAILED(m_device->CreateTexture2D(&s, nullptr, &m_staging)))
            {
                return false;
            }
        }

        m_context->CopyResource(m_staging.Get(), texture.Get());
        D3D11_MAPPED_SUBRESOURCE map{};

        if (FAILED(m_context->Map(m_staging.Get(), 0, D3D11_MAP_READ, 0, &map)))
        {
            return false;
        }

        const auto* from = static_cast<const std::uint8_t*>(map.pData);

        if (rotated())
        {
            turn(from, int(map.RowPitch), int(d.Width), int(d.Height));
        }
        else if (dirty.empty())
        {
            Pixels::copy(from, int(map.RowPitch), m_base.get(), { 0, 0, int(d.Width), int(d.Height) });
        }

        for (const Rect& r : dirty)
        {
            Pixels::copy(from, int(map.RowPitch), m_base.get(), r);
        }

        m_context->Unmap(m_staging.Get(), 0);
        return true;
    }

    // The texture is as the panel scans it; the desktop is turned.
    void turn(const std::uint8_t* from, int pitch, int w, int h) const
    {
        Picture& to = *m_base;
        for (int y = 0; y < to.height(); ++y)
        {
            for (int x = 0; x < to.width(); ++x)
            {
                int sx = x, sy = y;

                switch (m_output.desc.Rotation)
                {
                case DXGI_MODE_ROTATION_ROTATE90:
                    sx = y;
                    sy = h - 1 - x;
                    break;
                case DXGI_MODE_ROTATION_ROTATE180:
                    sx = w - 1 - x;
                    sy = h - 1 - y;
                    break;
                case DXGI_MODE_ROTATION_ROTATE270:
                    sx = w - 1 - y;
                    sy = x;
                    break;
                default:
                    break;
                }

                if (sx < 0 || sy < 0 || sx >= w || sy >= h)
                {
                    continue;
                }

                std::memcpy(to.data() + std::ptrdiff_t(y) * to.stride() + x * 4,
                            from + std::ptrdiff_t(sy) * pitch + sx * 4, 4);
            }
        }
    }

    void readPointer(const DXGI_OUTDUPL_FRAME_INFO& info)
    {
        m_pointerShown = info.PointerPosition.Visible != FALSE;
        m_pointerX = int(info.PointerPosition.Position.x);
        m_pointerY = int(info.PointerPosition.Position.y);

        if (info.PointerShapeBufferSize == 0)
        {
            return;
        }

        std::vector<std::uint8_t> bytes(info.PointerShapeBufferSize);
        UINT used = 0;
        DXGI_OUTDUPL_POINTER_SHAPE_INFO s{};

        if (FAILED(m_dup->GetFramePointerShape(UINT(bytes.size()), bytes.data(), &used, &s)))
        {
            return;
        }

        const bool mono = s.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME;
        PointerShape p;
        p.width = int(s.Width);
        p.height = int(mono ? s.Height / 2 : s.Height);

        if (std::size_t(s.Pitch) * s.Height > bytes.size() || p.width > 512 || p.height > 512)
        {
            return;
        }

        p.argb.resize(std::size_t(p.width) * std::size_t(p.height));
        p.invert.resize(p.argb.size());

        for (int y = 0; y < p.height; ++y)
        {
            for (int x = 0; x < p.width; ++x)
            {
                const std::size_t i = std::size_t(y) * std::size_t(p.width) + std::size_t(x);
                if (mono)
                {
                    monoPixel(bytes, s, x, y, &p.argb[i], &p.invert[i]);
                }
                else
                {
                    colourPixel(bytes, s, x, y, &p.argb[i], &p.invert[i]);
                }
            }
        }

        m_pointer = std::move(p);
        m_hotX = int(s.HotSpot.x);
        m_hotY = int(s.HotSpot.y);
        m_look = PointerPack::look(m_pointer, m_hotX, m_hotY);
    }

    // An AND mask over an XOR mask: both set means "invert the screen".
    static void monoPixel(const std::vector<std::uint8_t>& b, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& s, int x, int y,
                          std::uint32_t* argb, std::uint8_t* invert)
    {
        const auto bit = [&](std::size_t row)
        {
            return (b[row * s.Pitch + std::size_t(x) / 8] >> (7 - x % 8)) & 1;
        };

        const int andBit = bit(std::size_t(y)), xorBit = bit(std::size_t(y) + s.Height / 2);
        *invert = andBit && xorBit;
        *argb = andBit ? 0 : xorBit ? 0xFFFFFFFFu : 0xFF000000u;
    }

    static void colourPixel(const std::vector<std::uint8_t>& b, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& s, int x, int y,
                            std::uint32_t* argb, std::uint8_t* invert)
    {
        std::uint32_t c = 0;
        std::memcpy(&c, b.data() + std::size_t(y) * s.Pitch + std::size_t(x) * 4, 4);

        if (s.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR)
        { // alpha 0xFF: XOR with the screen; 0: replace it
            const bool x_or = (c >> 24) != 0;
            *invert = x_or && (c & 0xFFFFFF) != 0;
            *argb = x_or ? 0 : c | 0xFF000000u;
            return;
        }

        const std::uint32_t a = c >> 24;
        const auto pre = [&](int shift)
        {
            return (((c >> shift) & 255) * a / 255) << shift;
        };

        *argb = (a << 24) | pre(16) | pre(8) | pre(0);
    }

    Output m_output;
    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    ComPtr<IDXGIOutputDuplication> m_dup;
    ComPtr<ID3D11Texture2D> m_staging;
    std::shared_ptr<Picture> m_base; // the desktop without the pointer
    PointerShape m_pointer;
    std::shared_ptr<const Pointer::Look> m_look; // not told of yet
    int m_pointerX = 0, m_pointerY = 0, m_hotX = 0, m_hotY = 0;
    bool m_pointerShown = false, m_first = true;
};

// Tells the person's own mouse and keyboard from what SendInput made: Windows marks the latter. Only that mark is
// noted, never which key it was. While LocalHold says so, nothing of theirs goes on from here. Runs while the desktop is open for control; the
// hooks are gone with this process, and Windows drops them itself when they don't answer in time.
class LocalEvents
{
public:
    using OutFn = std::function<void()>;

    LocalEvents(bool everywhere, OutFn out)
        : m_everywhere(everywhere),
          m_out(std::move(out))
    {}

    ~LocalEvents() { stop(); }

    void start()
    {
        if (m_thread.joinable())
        {
            return;
        }

        std::promise<DWORD> ready;
        auto id = ready.get_future();
        m_thread = std::thread(
            [this, r = std::move(ready)]() mutable
            {
                run(std::move(r));
            });
        m_id = id.get();
    }

    void stop()
    {
        if (!m_thread.joinable())
        {
            return;
        }

        PostThreadMessageW(m_id, WM_QUIT, 0, 0);
        m_thread.join();
        s_hold.set(false);
    }

    desk::LocalInput hold(bool on)
    {
        if (!m_thread.joinable())
        {
            return on ? desk::LocalInput::Cannot : desk::LocalInput::Free;
        }

        if (on && m_everywhere)
        {
            PostThreadMessageW(m_id, kFollow, 0, 0); // hooks belong to a desktop, and another may be at the screen now
        }

        if (on && !m_hooked)
        {
            s_hold.set(false);
            return desk::LocalInput::Cannot;
        }

        s_hold.set(on);
        return s_hold.on() ? desk::LocalInput::Held : desk::LocalInput::Free;
    }

    static Clock::time_point last() { return s_last.load(); }

private:
    void run(std::promise<DWORD> ready)
    {
        MSG m;
        PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE); // makes the thread's message queue before anyone posts to it
        s_thread = GetCurrentThreadId();

        if (m_everywhere)
        {
            InputDesktop::follow();
        }

        hook();
        ready.set_value(GetCurrentThreadId());

        while (GetMessageW(&m, nullptr, 0, 0) > 0)
        {
            if (m.message == kOut)
            {
                m_out(); // not from within the hook, which has to answer at once
            }
            else if (m.message == kFollow)
            {
                follow();
            }
            else
            {
                DispatchMessageW(&m);
            }
        }

        unhook();
    }

    void hook()
    {
        const HINSTANCE self = GetModuleHandleW(nullptr);
        m_mouse = SetWindowsHookExW(WH_MOUSE_LL, &onMouse, self, 0);
        m_keys = SetWindowsHookExW(WH_KEYBOARD_LL, &onKey, self, 0);
        m_hooked = m_mouse && m_keys;
    }

    void unhook()
    {
        m_hooked = false;

        if (m_mouse)
        {
            UnhookWindowsHookEx(m_mouse);
        }

        if (m_keys)
        {
            UnhookWindowsHookEx(m_keys);
        }

        m_mouse = m_keys = nullptr;
    }

    // A thread with hooks can't change its desktop.
    void follow()
    {
        if (InputDesktop::followed())
        {
            return;
        }

        unhook();
        InputDesktop::follow();
        hook();
    }

    static LRESULT answer(LocalHold::Answer a, int code, WPARAM w, LPARAM l)
    {
        if (a == LocalHold::Answer::Out)
        {
            PostThreadMessageW(s_thread, kOut, 0, 0);
        }

        if (a != LocalHold::Answer::Passes)
        {
            return 1;
        }

        s_last = Clock::now();
        return CallNextHookEx(nullptr, code, w, l);
    }

    static LocalHold::Answer button(WPARAM w, DWORD data)
    {
        switch (w)
        {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
            return s_hold.button(1, w == WM_LBUTTONDOWN);
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
            return s_hold.button(2, w == WM_RBUTTONDOWN);
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
            return s_hold.button(3, w == WM_MBUTTONDOWN);
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
            return s_hold.button(3 + HIWORD(data), w == WM_XBUTTONDOWN);
        default:
            return s_hold.other();
        }
    }

    static LRESULT CALLBACK onMouse(int code, WPARAM w, LPARAM l)
    {
        const auto& m = *reinterpret_cast<const MSLLHOOKSTRUCT*>(l);

        if (code != HC_ACTION || (m.flags & LLMHF_INJECTED))
        {
            return CallNextHookEx(nullptr, code, w, l);
        }

        return answer(button(w, m.mouseData), code, w, l);
    }

    static LRESULT CALLBACK onKey(int code, WPARAM w, LPARAM l)
    {
        const auto& k = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(l);

        if (code != HC_ACTION || (k.flags & LLKHF_INJECTED))
        {
            return CallNextHookEx(nullptr, code, w, l);
        }

        const DWORD which = k.scanCode | (k.flags & LLKHF_EXTENDED ? 0x100u : 0u);
        return answer(s_hold.key(which, k.vkCode == VK_ESCAPE, !(k.flags & LLKHF_UP)), code, w, l);
    }

    static constexpr UINT kOut = WM_APP + 1, kFollow = WM_APP + 2;
    static inline std::atomic<Clock::time_point> s_last
    {
        Clock::time_point{}
    };
    static inline LocalHold s_hold; // a hook gets nothing of ours handed over, and one desktop is open at a time
    static inline std::atomic<DWORD> s_thread{ 0 };
    const bool m_everywhere;
    const OutFn m_out;
    HHOOK m_mouse = nullptr, m_keys = nullptr; // the thread's
    std::atomic<bool> m_hooked{ false };
    std::thread m_thread;
    DWORD m_id = 0;
};

class WinDesktop final : public Desktop
{
public:
    explicit WinDesktop(bool everywhere = false)
        : m_everywhere(everywhere),
          m_local(everywhere,
                  [this]
                  {
                      ended("ended-here");
                  })
    {}

    ~WinDesktop() override { close(); }

    std::string backend() const override { return m_everywhere ? "windows-system" : "windows"; }

    Permissions permissions() override
    {
        return { {}, {}, true, true };
    } // Windows asks nobody: our own consent is the only gate

    SessionState sessionState() override
    {
        WTSINFOEXW* info = nullptr;

        DWORD size = 0;
        if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                         reinterpret_cast<LPWSTR*>(&info), &size) ||
            !info)
        {
            return SessionState::Unknown;
        }

        const bool known = info->Level == 1;
        const LONG flags = known ? info->Data.WTSInfoExLevel1.SessionFlags : WTS_SESSIONSTATE_UNKNOWN;
        const WTS_CONNECTSTATE_CLASS state = known ? info->Data.WTSInfoExLevel1.SessionState : WTSDown;
        WTSFreeMemory(info);

        if (m_everywhere)
        {
            return everywhere(state, flags);
        }

        if (state != WTSActive)
        {
            return SessionState::NoUser;
        }

        if (flags == WTS_SESSIONSTATE_LOCK)
        {
            return SessionState::Locked;
        }

        if (flags != WTS_SESSIONSTATE_UNLOCK)
        {
            return SessionState::Unknown;
        }

        return releaseLeftovers(ordinaryDesktop() ? SessionState::Active : SessionState::Secure);
    }

    bool open(Scope scope, std::string* err) override
    {
        wake();

        if (Output::all().empty())
        {
            *err = "this session has no screen that can be shared";
            return false;
        }

        if (scope == Scope::Control)
        {
            m_local.start();
        }

        m_open = m_wanted = true;
        return true;
    }

    void close() override
    {
        stopCapture();
        m_wanted = false;
        releaseAll();
        m_local.stop();
        m_open = false;
    }

    std::vector<Display> displays() override
    {
        std::vector<Display> out;

        for (const Output& o : Output::all())
        {
            const RECT& r = o.desc.DesktopCoordinates;
            out.push_back(
                { "Display " + std::to_string(out.size() + 1), o.width(), o.height(), r.left == 0 && r.top == 0 });
        }

        return out;
    }

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override
    {
        stopCapture();

        if (!m_open || display < 0 || std::size_t(display) >= Output::all().size())
        {
            *err = "no such display";
            return false;
        }

        m_capturing = true;
        m_thread = std::thread(
            [this, display, maxFps, sink = std::move(sink), apart = PointerTeller(m_pointerSink)]() mutable
            {
                capture(display, maxFps, sink, apart);
            });
        return true;
    }

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override
    {
        m_capturing = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    bool inject(const InputEvent& e, std::string* err) override
    {
        const std::lock_guard lock(m_lock);

        if (!m_open)
        {
            *err = "the desktop is not open";
            return false;
        }

        std::vector<INPUT> in = inputs(e);

        if (in.empty())
        {
            *err = "this key or display does not exist here";
            return false;
        }

        if (m_everywhere)
        {
            InputDesktop::follow();
        }

        if (SendInput(UINT(in.size()), in.data(), sizeof(INPUT)) != in.size())
        {
            *err = "Windows refused the input (a window with administrator rights may be in front)";
            return false;
        }

        m_held.note(e);
        return true;
    }

    // Input goes to the desktop in front: while UAC's prompt or the lock screen is, a release would be lost there.
    void releaseAll() override
    {
        const std::lock_guard lock(m_lock);

        if (m_held.empty() || !(m_everywhere ? InputDesktop::follow() : ordinaryDesktop()))
        {
            return;
        }

        m_held.release(
            [this](const InputEvent& e)
            {
                std::vector<INPUT> in = inputs(e);
                return in.empty() || SendInput(UINT(in.size()), in.data(), sizeof(INPUT)) == in.size();
            });
    }

    // Asked for a few times a second in a session and every few seconds otherwise: what is still held goes now.
    SessionState releaseLeftovers(SessionState s)
    {
        if (s == SessionState::Active && !m_wanted)
        {
            releaseAll();
        }

        return s;
    }

    Clock::time_point lastLocalInput() override { return LocalEvents::last(); }

    desk::LocalInput holdLocal(bool on) override { return m_local.hold(on); }

    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_lock);
        m_ended = std::move(f);
    }

private:
    // A display that Windows switched off gives no pictures, and only input brings it back.
    void wake() const
    {
        if (m_everywhere)
        {
            InputDesktop::follow();
        }

        INPUT nudge[] = { mouse(MOUSEEVENTF_MOVE, 1, 0), mouse(MOUSEEVENTF_MOVE, -1, 0) };
        SendInput(2, nudge, sizeof(INPUT));
    }

    // UAC's prompt and the lock screen are on desktops an ordinary program may not even open.
    static bool ordinaryDesktop()
    {
        const HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);

        if (!d)
        {
            return false;
        }

        const std::wstring name = InputDesktop::nameOf(d);
        CloseDesktop(d);
        return _wcsicmp(name.c_str(), L"Default") == 0;
    }

    // For the helper: this session may have nobody signed in, and is of no use once another is at the screen.
    static SessionState everywhere(WTS_CONNECTSTATE_CLASS state, LONG flags)
    {
        DWORD mine = 0;
        if (!ProcessIdToSessionId(GetCurrentProcessId(), &mine) || mine != WTSGetActiveConsoleSessionId())
        {
            return SessionState::Unknown;
        }

        if (state != WTSActive && state != WTSConnected)
        {
            return SessionState::Unknown;
        }

        LPWSTR name = nullptr;
        DWORD bytes = 0;
        const bool known =
            WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSUserName, &name, &bytes) &&
            name;
        const bool nobody = known && *name == L'\0';

        if (known)
        {
            WTSFreeMemory(name);
        }

        if (nobody)
        {
            return SessionState::NoUser;
        }

        if (flags == WTS_SESSIONSTATE_LOCK)
        {
            return SessionState::Locked;
        }

        return ordinaryDesktop() ? SessionState::Active : SessionState::Secure;
    }

    void capture(int display, int maxFps, const FrameSink& sink, PointerTeller& apart)
    {
        const auto every = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(0.8 / maxFps));
        std::optional<Duplication> dup;
        auto lostAt = Clock::now(), begunAt = lostAt;
        Clock::time_point last{};
        bool any = false;
        SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED); // until this thread ends

        while (m_capturing)
        {
            if (!dup)
            { // at the start, after a mode change, and while UAC's prompt is up
                if (m_everywhere)
                {
                    InputDesktop::follow(); // access is lost when another desktop comes to the screen
                }

                const auto all = Output::all();
                dup.emplace();

                if (std::size_t(display) < all.size() && dup->begin(all[std::size_t(display)]))
                {
                    begunAt = Clock::now();
                    any = false;
                    continue;
                }

                dup.reset();

                if (Clock::now() - lostAt > std::chrono::seconds(10) && ordinaryDesktop())
                {
                    return ended("capture");
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }

            Frame f;
            const auto got = dup->next(&f, 100, apart);
            lostAt = Clock::now();

            if (got == Duplication::Got::Lost)
            {
                dup.reset();
            }

            // The first picture comes at once, unless it was begun while the display was off: then none ever does.
            if (got == Duplication::Got::Nothing && !any && Clock::now() - begunAt > std::chrono::seconds(1))
            {
                wake();
                dup.reset();
            }

            if (got != Duplication::Got::Picture)
            {
                continue;
            }

            any = true;
            sink(std::move(f));
            std::this_thread::sleep_until(last + every); // changes meanwhile are gathered into the next picture
            last = Clock::now();
        }
    }

    void ended(const std::string& reason)
    {
        EndedFn f;

        {
            const std::lock_guard lock(m_lock);
            f = m_ended;
        }

        if (f)
        {
            f(reason);
        }
    }

    static INPUT mouse(DWORD flags, LONG x = 0, LONG y = 0, LONG data = 0)
    {
        INPUT i{};
        i.type = INPUT_MOUSE;
        i.mi.dx = x;
        i.mi.dy = y;
        i.mi.mouseData = DWORD(data);
        i.mi.dwFlags = flags;
        return i;
    }

    static INPUT key(WORD vk, WORD scan, DWORD flags)
    {
        INPUT i{};
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = vk;
        i.ki.wScan = scan;
        i.ki.dwFlags = flags;
        return i;
    }

    std::vector<INPUT> inputs(const InputEvent& e)
    {
        switch (e.kind)
        {
        case InputEvent::Kind::Move:
            return move(e);
        case InputEvent::Kind::Button:
            return button(e);
        case InputEvent::Kind::Scroll:
        {
            std::vector<INPUT> out;

            if (e.dy != 0)
            {
                out.push_back(mouse(MOUSEEVENTF_WHEEL, 0, 0, LONG(std::lround(-WheelNotches::of(e.dy) * WHEEL_DELTA))));
            }

            if (e.dx != 0)
            {
                out.push_back(mouse(MOUSEEVENTF_HWHEEL, 0, 0, LONG(std::lround(WheelNotches::of(e.dx) * WHEEL_DELTA))));
            }

            return out;
        }
        case InputEvent::Kind::Key:
            return keyPress(e);
        case InputEvent::Kind::Text:
            return text(e.text);
        }

        return {};
    }

    // Absolute positions are 0..65535 over all monitors together.
    std::vector<INPUT> move(const InputEvent& e)
    {
        const auto now = Clock::now();
        if (now - m_monitorsAt > std::chrono::seconds(1))
        { // listing them is too slow for every move
            m_monitors.clear();

            for (const Output& o : Output::all())
            {
                m_monitors.push_back(o.desc.DesktopCoordinates);
            }

            m_monitorsAt = now;
        }

        if (e.display < 0 || std::size_t(e.display) >= m_monitors.size())
        {
            return {};
        }

        const RECT& r = m_monitors[std::size_t(e.display)];
        const double x = r.left + e.x * (r.right - r.left - 1), y = r.top + e.y * (r.bottom - r.top - 1);
        const double left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const double w = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN)),
                     h = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
        return
        {
            mouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
                  LONG((x - left + 0.5) * 65536 / w), LONG((y - top + 0.5) * 65536 / h))
        };
    }

    static std::vector<INPUT> button(const InputEvent& e)
    {
        switch (e.button)
        {
        case MouseButton::Left:
            return { mouse(e.down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP) };
        case MouseButton::Right:
            return { mouse(e.down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP) };
        case MouseButton::Middle:
            return { mouse(e.down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP) };
        case MouseButton::Back:
            return { mouse(e.down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP, 0, 0, XBUTTON1) };
        case MouseButton::Forward:
            return { mouse(e.down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP, 0, 0, XBUTTON2) };
        }

        return {};
    }

    // By position (scan code). Pause and Num Lock share one, so those two go by name.
    static std::vector<INPUT> keyPress(const InputEvent& e)
    {
        const auto scan = KeyMap::windowsScan(e.usage);

        if (!scan)
        {
            return {};
        }

        const DWORD up = e.down ? 0 : KEYEVENTF_KEYUP;

        if (*scan == 0x45)
        {
            return { key(VK_PAUSE, 0, up) };
        }

        if (*scan == 0x145)
        {
            return { key(VK_NUMLOCK, 0x45, up | KEYEVENTF_EXTENDEDKEY) };
        }

        return { key(0, WORD(*scan & 0xFF), up | KEYEVENTF_SCANCODE | (*scan & 0x100 ? KEYEVENTF_EXTENDEDKEY : 0)) };
    }

    static std::vector<INPUT> text(const std::string& utf8)
    {
        std::vector<INPUT> out;

        for (const char16_t c : base::Text::toUtf16(utf8))
        {
            out.push_back(key(0, WORD(c), KEYEVENTF_UNICODE));
            out.push_back(key(0, WORD(c), KEYEVENTF_UNICODE | KEYEVENTF_KEYUP));
        }

        return out;
    }

    const bool m_everywhere;
    std::mutex m_lock;
    HeldInput m_held;
    std::vector<RECT> m_monitors;
    Clock::time_point m_monitorsAt{};
    EndedFn m_ended;
    PointerSink m_pointerSink; // the session's thread
    LocalEvents m_local;
    std::thread m_thread;
    std::atomic<bool> m_open{ false }, m_capturing{ false };
    std::atomic<bool> m_wanted{ false }; // keys may be held on purpose; when not, any that are must be let go
};

} // namespace

std::unique_ptr<Desktop> Backends::make(const std::string&)
{
    return std::make_unique<WinDesktop>();
}

std::unique_ptr<Desktop> Backends::unattended()
{
    SetProcessDpiAwarenessContext(
        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // the app's window system does this for it: true pixels
    return std::make_unique<WinDesktop>(true);
}

} // namespace updraft::desk
