// +--------------------------------------------------------------------------------------------------+
// | File:        PaneSizes.h                                                                         |
// | Description: How wide or high a person made the panes of this program's windows, and which ones  |
// |              they folded.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <memory>

class QJSEngine;
class QQmlEngine;

namespace updraft::quick_style
{

// How wide or high a person made the panes of this program's windows, and which ones they folded. A pane that nobody
// touched is not in it: it has its usual size.
class UPDRAFT_QUICK_STYLE_EXPORT PaneSizes : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap sizes READ sizes NOTIFY changed FINAL)
    Q_PROPERTY(QStringList folded READ folded NOTIFY changed FINAL)
public:
    static constexpr int kLeast = 20;
    static constexpr int kMost = 10000;

    static PaneSizes* instance();
    static PaneSizes* create(QQmlEngine*, QJSEngine*);

    void keepIn(std::unique_ptr<QSettings> settings); // each program has its own part of it; null forgets everything

    const QVariantMap& sizes() const { return m_sizes; }

    const QStringList& folded() const { return m_folded; }

    Q_INVOKABLE void set(const QString& pane, qreal size); // while it is pulled: not stored yet
    Q_INVOKABLE void reset(const QString& pane);           // its usual size, and unfolded
    Q_INVOKABLE void fold(const QString& pane, bool on);
    Q_INVOKABLE void save();

signals:
    void changed();

private:
    explicit PaneSizes(QObject* parent = nullptr);
    void load();
    static QString group();

    std::unique_ptr<QSettings> m_settings;
    QVariantMap m_sizes;
    QStringList m_folded;
};

} // namespace updraft::quick_style
