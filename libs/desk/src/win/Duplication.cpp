#include "Duplication.h"

#include "../PointerTeller.h"
#include "Com.h"
#include "Output.h"
#include "updraft/desk/Pixels.h"
#include "updraft/desk/PointerPack.h"
#include "updraft/desk/PointerShape.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>

namespace updraft::desk
{

bool Duplication::begin(const Output& o)
{
    m_output = o;

    if (FAILED(D3D11CreateDevice(o.adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 nullptr, 0, D3D11_SDK_VERSION, &m_device, nullptr, &m_context)))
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

std::shared_ptr<Picture> Duplication::composed(bool withPointer) const
{
    auto picture = std::make_shared<Picture>(*m_base);

    if (withPointer)
    {
        Pixels::drawPointer(picture.get(), m_pointer, m_pointerX, m_pointerY);
    }

    return picture;
}

Duplication::Got Duplication::next(Frame* out, UINT waitMs, PointerTeller& apart)
{
    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> resource;
    const HRESULT status = m_dup->AcquireNextFrame(waitMs, &info, &resource);

    if (status == DXGI_ERROR_WAIT_TIMEOUT)
    {
        return Got::Nothing;
    }

    if (FAILED(status))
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

    bool ok = true;
    bool screen = false;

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
    out->image = composed(m_pointerShown && !apart);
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

std::vector<Rect> Duplication::changes(const DXGI_OUTDUPL_FRAME_INFO& info) const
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

bool Duplication::copy(IDXGIResource* resource, const std::vector<Rect>& dirty)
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
        turn({ from, int(map.RowPitch), int(d.Width), int(d.Height) });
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

void Duplication::turn(const Panel& from) const
{
    for (int y = 0; y < m_base->height(); ++y)
    {
        turnRow(from, y);
    }
}

void Duplication::turnRow(const Panel& from, int y) const
{
    Picture& to = *m_base;
    for (int x = 0; x < to.width(); ++x)
    {
        const auto [sx, sy] = onPanel(from, x, y);

        if (sx < 0 || sy < 0 || sx >= from.width || sy >= from.height)
        {
            continue;
        }

        std::memcpy(to.data() + std::ptrdiff_t(y) * to.stride() + x * 4,
                    from.pixels + std::ptrdiff_t(sy) * from.pitch + sx * 4, 4);
    }
}

std::pair<int, int> Duplication::onPanel(const Panel& panel, int x, int y) const
{
    switch (m_output.desc.Rotation)
    {
    case DXGI_MODE_ROTATION_ROTATE90:
        return { y, panel.height - 1 - x };
    case DXGI_MODE_ROTATION_ROTATE180:
        return { panel.width - 1 - x, panel.height - 1 - y };
    case DXGI_MODE_ROTATION_ROTATE270:
        return { panel.width - 1 - y, x };
    default:
        return { x, y };
    }
}

void Duplication::readPointer(const DXGI_OUTDUPL_FRAME_INFO& info)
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
    PointerShape shape;
    shape.width = int(s.Width);
    shape.height = int(mono ? s.Height / 2 : s.Height);

    if (std::size_t(s.Pitch) * s.Height > bytes.size() || shape.width > 512 || shape.height > 512)
    {
        return;
    }

    shape.argb.resize(std::size_t(shape.width) * std::size_t(shape.height));
    shape.invert.resize(shape.argb.size());

    const ReadPixel readPixel = mono ? &Duplication::monoPixel : &Duplication::colourPixel;
    for (int y = 0; y < shape.height; ++y)
    {
        for (int x = 0; x < shape.width; ++x)
        {
            const std::size_t i = std::size_t(y) * std::size_t(shape.width) + std::size_t(x);

            readPixel(bytes, s, x, y, &shape.argb[i], &shape.invert[i]);
        }
    }

    m_pointer = std::move(shape);
    m_hotX = int(s.HotSpot.x);
    m_hotY = int(s.HotSpot.y);
    m_look = PointerPack::look(m_pointer, m_hotX, m_hotY);
}

void Duplication::monoPixel(const std::vector<std::uint8_t>& b, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& s, int x, int y,
                            std::uint32_t* argb, std::uint8_t* invert)
{
    const auto bit = [&](std::size_t row)
    {
        return (b[row * s.Pitch + std::size_t(x) / 8] >> (7 - x % 8)) & 1;
    };

    const int andBit = bit(std::size_t(y));
    const int xorBit = bit(std::size_t(y) + s.Height / 2);
    *invert = andBit && xorBit;
    *argb = andBit ? 0 : xorBit ? 0xFFFFFFFFu : 0xFF000000u;
}

void Duplication::colourPixel(const std::vector<std::uint8_t>& b, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& s, int x,
                              int y, std::uint32_t* argb, std::uint8_t* invert)
{
    std::uint32_t c = 0;

    std::memcpy(&c, b.data() + std::size_t(y) * s.Pitch + std::size_t(x) * 4, 4);

    if (s.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR)
    {
        // alpha 0xFF: XOR with the screen; 0: replace it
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

} // namespace updraft::desk
