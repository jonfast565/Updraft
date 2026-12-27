// +--------------------------------------------------------------------------------------------------+
// | File:        CardEncoder.h                                                                       |
// | Description: Linux: encodes a screen as H.264 on the graphics card.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Card.h"
#include "Stream.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Encoder.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

class CardEncoder final : public Encoder
{
public:
    explicit CardEncoder(std::unique_ptr<Card> card)
        : m_card(std::move(card))
    {}

    Codec codec() const override { return Codec::H264; }

    void configure(const EncodeSettings& s) override { m_settings = s; }

    std::optional<Packet> encode(const Frame& f, bool key, std::string* err) override;

private:
    std::unique_ptr<Card> m_card;
    std::unique_ptr<Stream> m_stream; // before the card
    EncodeSettings m_settings;
};

} // namespace updraft::desk
