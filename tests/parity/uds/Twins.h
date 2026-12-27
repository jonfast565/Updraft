// +--------------------------------------------------------------------------------------------------+
// | File:        Twins.h                                                                             |
// | Description: Two identical trees, one per implementation, and a snapshot to compare them.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestUtil.h"

#include <QTemporaryDir>
#include <QtCore>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <QByteArray>
#include <QString>
#include <QStringList>

namespace reference
{

using namespace updraft;

} // namespace reference

// Two identical trees, one per implementation, and a snapshot to compare them.
class Twins
{
public:
    Twins()
    {
        for (QTemporaryDir* d : { &m_a, &m_b })
        {
            build(d->path());
        }
    }

    QString a(const QString& rel) const { return m_a.path() + u'/' + rel; }

    std::string b(const QString& rel) const { return (m_b.path() + u'/' + rel).toStdString(); }

    QStringList stdTree() const { return snapshot(m_b.path()); }

    QString differences() const;

private:
    static void put(const QString& p, const QByteArray& data, int mode);

    static void build(const QString& r);

    static QStringList snapshot(const QString& root);

    QTemporaryDir m_a;
    QTemporaryDir m_b;
};
