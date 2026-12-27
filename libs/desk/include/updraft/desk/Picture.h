// +--------------------------------------------------------------------------------------------------+
// | File:        Picture.h                                                                           |
// | Description: An image in memory.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/desk/Image.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace updraft::desk
{

// An image in memory.
class UPDRAFT_DESK_EXPORT Picture final : public Image
{
public:
    Picture(int width, int height)
        : m_width(width),
          m_height(height),
          m_data(std::size_t(width) * std::size_t(height) * 4)
    {}

    int width() const override { return m_width; }

    int height() const override { return m_height; }

    int stride() const override { return m_width * 4; }

    const std::uint8_t* pixels() const override { return m_data.data(); }

    std::uint8_t* data() { return m_data.data(); }

    static std::shared_ptr<Picture> scaled(const Image& from, int width, int height);

private:
    int m_width;
    int m_height;
    std::vector<std::uint8_t> m_data;
};

} // namespace updraft::desk
