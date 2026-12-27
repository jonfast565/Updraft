// +--------------------------------------------------------------------------------------------------+
// | File:        Duplication.h                                                                       |
// | Description: One monitor's duplication: gets pictures until the desktop changes under it.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../PointerTeller.h"
#include "Com.h"
#include "Output.h"
#include "updraft/desk/Picture.h"
#include "updraft/desk/PointerShape.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace updraft::desk
{

// One monitor's duplication: gets pictures until the desktop changes under it.
class Duplication
{
public:
    bool begin(const Output& o);

    enum class Got
    {
        Picture,
        Nothing,
        Lost
    };

    // With `apart` the pointer goes there, and is not drawn in.
    Got next(Frame* out, UINT waitMs, PointerTeller& apart);

private:
    // The texture, as the panel scans it.
    struct Panel
    {
        const std::uint8_t* pixels;
        int pitch;
        int width;
        int height;
    };

    using ReadPixel = void (*)(const std::vector<std::uint8_t>&, const DXGI_OUTDUPL_POINTER_SHAPE_INFO&, int, int,
                               std::uint32_t*, std::uint8_t*);

    bool rotated() const
    {
        return m_output.desc.Rotation != DXGI_MODE_ROTATION_IDENTITY &&
               m_output.desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED;
    }

    Rect pointerRect() const
    {
        return m_pointerShown ? Rect{ m_pointerX, m_pointerY, m_pointer.width, m_pointer.height } : Rect{};
    }

    std::shared_ptr<Picture> composed(bool withPointer) const; // a copy of the desktop

    // What changed since the last picture; empty when it is not known (then everything may have).
    std::vector<Rect> changes(const DXGI_OUTDUPL_FRAME_INFO& info) const;

    bool copy(IDXGIResource* resource, const std::vector<Rect>& dirty);

    // The texture is as the panel scans it; the desktop is turned.
    void turn(const Panel& from) const;
    void turnRow(const Panel& from, int y) const;
    std::pair<int, int> onPanel(const Panel& panel, int x, int y) const; // where a pixel of the desktop is on it

    void readPointer(const DXGI_OUTDUPL_FRAME_INFO& info);

    // An AND mask over an XOR mask: both set means "invert the screen".
    static void monoPixel(const std::vector<std::uint8_t>& b, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& s, int x, int y,
                          std::uint32_t* argb, std::uint8_t* invert);

    static void colourPixel(const std::vector<std::uint8_t>& b, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& s, int x, int y,
                            std::uint32_t* argb, std::uint8_t* invert);

    Output m_output;
    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    ComPtr<IDXGIOutputDuplication> m_dup;
    ComPtr<ID3D11Texture2D> m_staging;
    std::shared_ptr<Picture> m_base; // the desktop without the pointer
    PointerShape m_pointer;
    std::shared_ptr<const Pointer::Look> m_look; // not told of yet
    int m_pointerX = 0;
    int m_pointerY = 0;
    int m_hotX = 0;
    int m_hotY = 0;
    bool m_pointerShown = false;
    bool m_first = true;
};

} // namespace updraft::desk
