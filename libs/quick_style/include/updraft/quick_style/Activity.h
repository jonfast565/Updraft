// +--------------------------------------------------------------------------------------------------+
// | File:        Activity.h                                                                          |
// | Description: ui_style::Working for QML: whether something runs that a person waits for.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::quick_style
{

// ui_style::Working for QML: whether something runs that a person waits for.
class UPDRAFT_QUICK_STYLE_EXPORT Activity : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed FINAL)
public:
    explicit Activity(QObject* parent = nullptr);

    bool on() const;

signals:
    void changed();
};

} // namespace updraft::quick_style
