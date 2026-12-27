// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseNotes.h                                                                      |
// | Description: A publisher's release notes as text that can be shown: Markdown without HTML and    |
// |              without pictures, so nothing in them can load from anywhere.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QColor>
#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace updraft::quick_style
{

// A publisher's release notes as text that can be shown: Markdown without HTML and without pictures, so nothing in them
// can load from anywhere. Links are followed only to the web or to mail.
class UPDRAFT_QUICK_STYLE_EXPORT ReleaseNotes : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit ReleaseNotes(QObject* parent = nullptr)
        : QObject(parent)
    {}

    Q_INVOKABLE static QString html(const QString& markdown, const QColor& link);
    Q_INVOKABLE static void open(const QUrl& link);
    static std::function<void(const QUrl&)>& opener(); // tests put their own here
};

} // namespace updraft::quick_style
