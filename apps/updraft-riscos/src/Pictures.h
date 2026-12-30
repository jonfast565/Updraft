// +--------------------------------------------------------------------------------------------------+
// | File:        Pictures.h                                                                          |
// | Description: The pictures of the software catalogue as sprites, made when they are drawn first.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Box.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/View.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::riscos
{

// The pictures of the software catalogue as sprites, made when they are drawn first.
class Pictures
{
public:
    Pictures(legacy::Host& host, const std::string& folder)
        : m_host(host),
          m_folder(folder)
    {}

    struct Sprite
    {
        std::vector<int> area;

        void* of() { return area.data(); }

        void* first() { return reinterpret_cast<char*>(area.data()) + 16; }
    };

    Sprite& of(const legacy::View::Package& package, int side);

    void forget() { m_sprites.clear(); }

private:
    static Sprite made(const std::string& rgb, int side);
    std::string bytes(const legacy::View::Package& package) const;

    legacy::Host& m_host;
    std::string m_folder;
    std::map<std::string, Sprite> m_sprites;
};

} // namespace updraft::riscos
