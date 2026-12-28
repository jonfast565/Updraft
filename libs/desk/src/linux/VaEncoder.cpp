#include "VaEncoder.h"

#include "Card.h"
#include "CardEncoder.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

namespace updraft::desk
{

std::unique_ptr<Encoder> VaEncoder::make()
{
    auto card = Card::open();

    return card ? std::make_unique<CardEncoder>(std::move(card)) : nullptr;
}

} // namespace updraft::desk
