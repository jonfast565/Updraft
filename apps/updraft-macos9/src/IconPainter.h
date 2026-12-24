#pragma once
#include "updraft/lite/Contents.h"
#include "updraft/lite/Host.h"

#include <map>
#include <string>

#include <Quickdraw.h>

namespace updraft::macos9 {

// The pictures of the catalogue's packages, drawn as this Mac's screen can show them: in colors from System 7 on, else in black dots.
class IconPainter {
public:
    IconPainter(lite::Host &host, std::string folder) : m_host(host), m_folder(std::move(folder)) {}
    void draw(const lite::View::Package &package, int side, Point at, RGBColor paper);
    void forget() { m_kept.clear(); }        // the client may have fetched others

private:
    static constexpr std::size_t kMost = 48;   // in memory, of which a small Mac has 2 MB
    static bool colors();
    const std::string &bytes(const lite::View::Package &package);
    static void colored(const std::string &bytes, int side, Point at, RGBColor paper);
    static void dotted(const std::string &bytes, int side, Point at);
    static void copy(BitMap *from, int side, Point at, short mode);

    lite::Host &m_host;
    std::string m_folder;                    // the client's
    std::map<std::string, std::string> m_kept;
};

} // namespace updraft::macos9
