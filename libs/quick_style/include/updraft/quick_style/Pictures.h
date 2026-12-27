#pragma once
#include "updraft/quick_style/Export.h"

#include <QByteArray>
#include <QCache>
#include <QImage>
#include <QObject>
#include <QQuickPaintedItem>
#include <QSet>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::quick_style
{

// Pictures that come from outside, by their SHA-256: each asked for when it is first looked at, decoded within the limits of libs/pictures, and
// kept small. QML gets only what was decoded here, never an address to load from.
class UPDRAFT_QUICK_STYLE_EXPORT PictureShelf : public QObject
{
    Q_OBJECT
public:
    using Want = std::function<void(const QString& hash)>;
    explicit PictureShelf(Want want, QObject* parent = nullptr);
    QImage get(const QString& hash);                      // a null one while it is not here; `came` tells when it is
    void put(const QString& hash, const QByteArray& png); // empty, or no picture: it can't be had
    void tryAgain();                                      // for those that could not be had

    static constexpr int kSide = 128; // pixels: 64 points on a sharp screen

signals:
    void came(const QString& hash);

private:
    Want m_want;
    QCache<QString, QImage> m_kept;
    QSet<QString> m_asked, m_none;
};

// One of them, as large as fits.
class UPDRAFT_QUICK_STYLE_EXPORT PictureItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(UPicture)
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY changed FINAL)
    Q_PROPERTY(bool empty READ empty NOTIFY changed FINAL)
public:
    explicit PictureItem(QQuickItem* parent = nullptr)
        : QQuickPaintedItem(parent)
    {
        setImplicitSize(32, 32);
    }

    QImage image() const { return m_image; }

    void setImage(const QImage& i);

    bool empty() const { return m_image.isNull(); }

    void paint(QPainter* p) override;
signals:
    void changed();

private:
    QImage m_image;
};

} // namespace updraft::quick_style
