#include "updraft/quick_style/PaneSizes.h"

#include <QCoreApplication>
#include <QQmlEngine>

namespace updraft::quick_style
{

PaneSizes::PaneSizes(QObject* parent)
    : QObject(parent)
{}

PaneSizes* PaneSizes::instance()
{
    static PaneSizes* sizes = new PaneSizes(QCoreApplication::instance());

    return sizes;
}

PaneSizes* PaneSizes::create(QQmlEngine*, QJSEngine*)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

QString PaneSizes::group()
{
    return QStringLiteral("panes/") + QCoreApplication::applicationName();
}

void PaneSizes::keepIn(std::unique_ptr<QSettings> settings)
{
    m_settings = std::move(settings);
    m_sizes.clear();
    m_folded.clear();
    load();
    emit changed();
}

void PaneSizes::load()
{
    if (!m_settings)
    {
        return;
    }

    m_settings->beginGroup(group());
    m_folded = m_settings->value("folded").toStringList();
    m_settings->beginGroup("size");

    for (const QString& pane : m_settings->childKeys())
    {
        const int size = m_settings->value(pane).toInt();
        if (size >= kLeast && size <= kMost)
        {
            m_sizes.insert(pane, size);
        }
    }

    m_settings->endGroup();
    m_settings->endGroup();
}

void PaneSizes::save()
{
    if (!m_settings)
    {
        return;
    }

    m_settings->beginGroup(group());
    m_settings->setValue("folded", m_folded);
    m_settings->remove("size");
    m_settings->beginGroup("size");

    for (auto it = m_sizes.cbegin(); it != m_sizes.cend(); ++it)
    {
        m_settings->setValue(it.key(), it.value());
    }

    m_settings->endGroup();
    m_settings->endGroup();
}

void PaneSizes::set(const QString& pane, qreal size)
{
    m_sizes.insert(pane, qBound(kLeast, qRound(size), kMost));
    m_folded.removeAll(pane);
    emit changed();
}

void PaneSizes::reset(const QString& pane)
{
    m_sizes.remove(pane);
    m_folded.removeAll(pane);
    save();
    emit changed();
}

void PaneSizes::fold(const QString& pane, bool on)
{
    if (on == m_folded.contains(pane))
    {
        return;
    }

    if (on)
    {
        m_folded << pane;
    }
    else
    {
        m_folded.removeAll(pane);
    }

    emit changed();
}

} // namespace updraft::quick_style
