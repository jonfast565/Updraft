// +--------------------------------------------------------------------------------------------------+
// | File:        KeyedList.h                                                                         |
// | Description: A list whose rows are known by a key, so that a view (UGrid) can go through all of  |
// |              it, also through rows it has not drawn.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace updraft::quick_style
{

// A list whose rows are known by a key, so that a view (UGrid) can go through all of it, also through rows it has not
// drawn.
class UPDRAFT_QUICK_STYLE_EXPORT KeyedList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("a model made in C++")
public:
    using QAbstractListModel::QAbstractListModel;
    Q_INVOKABLE virtual int rowOf(const QString& key) const = 0; // -1: it has none
    Q_INVOKABLE virtual QString keyAt(int row) const = 0;
    // The first row from `from` on, and round to the start, whose name begins with this; -1 without one.
    Q_INVOKABLE virtual int match(const QString& text, int from) const = 0;
};

} // namespace updraft::quick_style
