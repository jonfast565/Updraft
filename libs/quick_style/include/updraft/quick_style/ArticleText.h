// +--------------------------------------------------------------------------------------------------+
// | File:        ArticleText.h                                                                       |
// | Description: An article of the help as text that can be shown.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QColor>
#include <QObject>
#include <QtQml/qqmlregistration.h>

class QTextDocument;

namespace updraft::quick_style
{

// An article of the help as text that can be shown. Unlike release notes it is our own and compiled in, so it may have
// pictures: those, and none from anywhere else.
class UPDRAFT_QUICK_STYLE_EXPORT ArticleText : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit ArticleText(QObject* parent = nullptr)
        : QObject(parent)
    {}

    // `width`: a wider picture is made as small.
    Q_INVOKABLE static QString html(const QString& markdown, const QColor& link, int width);
    static constexpr const char* kPictures = "/updraft/help/pictures/"; // in the resources

private:
    static void enlargeParts(QTextDocument& doc);
};

} // namespace updraft::quick_style
