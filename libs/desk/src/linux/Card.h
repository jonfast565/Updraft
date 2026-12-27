// +--------------------------------------------------------------------------------------------------+
// | File:        Card.h                                                                              |
// | Description: A graphics card that encodes H.264.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Va.h"

#include <va/va.h>
#include <va/va_drm.h>
#include <va/va_enc_h264.h>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <memory>

namespace updraft::desk
{

// A graphics card that encodes H.264.
class Card
{
public:
    static std::unique_ptr<Card> open();

    ~Card();

    VAConfigID config() const { return m_config; }

    bool holdsRate() const { return m_rate != VA_RC_CQP; }

    bool takes(unsigned header) const { return (m_headers & header) != 0; }

    const Va& va;
    VADisplay d = nullptr;

private:
    Card(const Va& v, int fd)
        : va(v),
          m_fd(fd)
    {}

    bool begin();

    bool configure(VAEntrypoint e);

    int m_fd;
    VAConfigID m_config = VA_INVALID_ID;
    unsigned m_rate = VA_RC_CQP;
    unsigned m_headers = 0;
};

} // namespace updraft::desk
