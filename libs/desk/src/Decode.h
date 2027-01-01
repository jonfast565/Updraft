// +--------------------------------------------------------------------------------------------------+
// | File:        Decode.h                                                                            |
// | Description: Reads each kind of screen sharing message from bytes, checking every value.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Reader.h"
#include "updraft/desk/Messages.h"
#include "updraft/desk/Wire.h"

#include <cmath>

namespace updraft::desk
{

class Decode
{
    using M = Messages;

public:
    static Codec codec(Reader& r)
    {
        const int c = r.u8(int(Codec::KeptTiles));

        r.check(c >= 1);
        return Codec(c);
    }

    static M::Ready ready(Reader& r);

    static InputEvent input(Reader& r);

    static M::Welcome welcome(Reader& r);

    static M::Video video(Reader& r);

    static M::Moves moves(Reader& r);

    static M::Pace pace(Reader& r);

    static M::PointerLook pointerLook(Reader& r);

    static M::PointerAt pointerAt(Reader& r)
    {
        const bool visible = r.flag();
        const double x = r.part();

        return { visible, x, r.part() };
    }

    static M::MacroState macroState(Reader& r);

    static M::SoundWish soundWish(Reader& r);

    static M::SoundOffer soundOffer(Reader& r);

    static M::SoundState soundState(Reader& r);

    static M::Sound sound(Reader& r);

    static std::optional<Wire::Any> any(int kind, Reader& r);

private:
    static SoundLine line(Reader& r);
    // What one side sends the other; nothing for a kind that the other side sends, or nobody.
    static std::optional<Wire::Any> fromViewer(int kind, Reader& r);
    static std::optional<Wire::Any> fromMachine(int kind, Reader& r);
};

} // namespace updraft::desk
