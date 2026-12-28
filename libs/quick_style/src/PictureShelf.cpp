#include "updraft/quick_style/PictureShelf.h"

#include "updraft/model/SoftwareIcon.h"
#include "updraft/pictures/Picture.h"

#include <QPainter>

#include <algorithm>

namespace updraft::quick_style
{

namespace
{

constexpr qsizetype kKeptBytes = 32 * 1024 * 1024;

}

PictureShelf::PictureShelf(Want want, QObject* parent)
    : QObject(parent),
      m_want(std::move(want)),
      m_kept(kKeptBytes)
{}

QImage PictureShelf::get(const QString& hash)
{
    if (hash.isEmpty() || m_none.contains(hash))
    {
        return {};
    }

    if (const QImage* kept = m_kept.object(hash))
    {
        return *kept;
    }

    if (!m_asked.contains(hash))
    {
        m_asked.insert(hash);
        m_want(hash);
    }

    return {};
}

void PictureShelf::put(const QString& hash, const QByteArray& png)
{
    m_asked.remove(hash);

    std::string why;
    const std::string_view bytes(png.constData(), std::size_t(png.size()));
    const auto picture = png.isEmpty() || !SoftwareIcon::problem(bytes, false).empty()
                             ? std::nullopt
                             : pictures::Picture::fromPng(bytes, &why);

    if (!picture)
    {
        m_none.insert(hash);
        return;
    }

    const pictures::Picture small = picture->square(std::min(kSide, picture->width()));
    const QImage image(reinterpret_cast<const uchar*>(small.pixels().data()), small.width(), small.height(),
                       small.width() * 4, QImage::Format_RGBA8888);
    auto* kept = new QImage(image.convertToFormat(QImage::Format_ARGB32_Premultiplied)); // its own pixels

    m_none.remove(hash);
    m_kept.insert(hash, kept, kept->sizeInBytes());
    emit came(hash);
}

void PictureShelf::tryAgain()
{
    m_none.clear();
    m_asked.clear();
}

} // namespace updraft::quick_style
