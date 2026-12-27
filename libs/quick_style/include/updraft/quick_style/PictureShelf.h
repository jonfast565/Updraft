// +--------------------------------------------------------------------------------------------------+
// | File:        PictureShelf.h                                                                      |
// | Description: Pictures that come from outside, by their SHA-256: each asked for when it is first  |
// |              looked at, decoded within the limits of libs/pictures, and kept small.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QByteArray>
#include <QCache>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <QString>

namespace updraft::quick_style
{

// Pictures that come from outside, by their SHA-256: each asked for when it is first looked at, decoded within the
// limits of libs/pictures, and kept small. QML gets only what was decoded here, never an address to load from.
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
    QSet<QString> m_asked;
    QSet<QString> m_none;
};

} // namespace updraft::quick_style
