#include "FileRegistry.h"

#include "RegValue.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/RegistryStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <QString>

namespace reference
{

bool FileRegistry::get(const QString& key, const QString& name, RegValue* out)
{
    const auto k = m_tree.constFind(key.toLower());

    if (k == m_tree.cend())
    {
        return false;
    }

    const auto v = k->constFind(name.toLower());

    if (v == k->cend())
    {
        return false;
    }

    if (out)
    {
        *out = *v;
    }

    return true;
}

bool FileRegistry::removeValue(const QString& key, const QString& name, QString* err)
{
    const auto k = m_tree.find(key.toLower());
    if (k != m_tree.end())
    {
        k->remove(name.toLower());
    }

    return save(err);
}

bool FileRegistry::keyExists(const QString& key)
{
    const QString p = key.toLower();
    for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
    {
        if (it.key() == p || it.key().startsWith(p + u'\\'))
        {
            return true;
        }
    }

    return false;
}

FileRegistry::RegTree FileRegistry::snapshot(const QString& key)
{
    RegTree out;

    const QString p = key.toLower();
    for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
    {
        if (it.key() == p || it.key().startsWith(p + u'\\'))
        {
            out.insert(it.key(), it.value());
        }
    }

    return out;
}

bool FileRegistry::removeTree(const QString& key, QString* err)
{
    const QString p = key.toLower();
    for (auto it = m_tree.begin(); it != m_tree.end();)
    {
        if (it.key() == p || it.key().startsWith(p + u'\\'))
        {
            it = m_tree.erase(it);
        }
        else
        {
            ++it;
        }
    }

    return save(err);
}

bool FileRegistry::removeKeyIfEmpty(const QString& key)
{
    const QString p = key.toLower();

    for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
    {
        if (it.key().startsWith(p + u'\\') || (it.key() == p && !it->isEmpty()))
        {
            return false;
        }
    }

    m_tree.remove(p);
    return save(nullptr);
}

void FileRegistry::load()
{
    QFile f(m_path);

    if (!f.open(QIODevice::ReadOnly))
    {
        return;
    }

    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (auto k = o.begin(); k != o.end(); ++k)
    {
        const QJsonObject vals = k->toObject();

        for (auto v = vals.begin(); v != vals.end(); ++v)
        {
            m_tree[k.key()][v.key()] = { v->toObject().value("t").toString(), v->toObject().value("v").toString() };
        }

        if (vals.isEmpty())
        {
            m_tree[k.key()];
        }
    }
}

bool FileRegistry::save(QString* err)
{
    QJsonObject o;

    for (auto k = m_tree.cbegin(); k != m_tree.cend(); ++k)
    {
        QJsonObject vals;

        for (auto v = k->cbegin(); v != k->cend(); ++v)
        {
            vals[v.key()] = QJsonObject
            {
                {
                    "t",
                    v->type
                },
                {
                    "v",
                    v->data
                }
            };
        }

        o[k.key()] = vals;
    }

    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile f(m_path);

    if (!f.open(QIODevice::WriteOnly))
    {
        if (err)
        {
            *err = f.errorString();
        }

        return false;
    }

    f.write(QJsonDocument(o).toJson());

    if (!f.commit())
    {
        if (err)
        {
            *err = f.errorString();
        }

        return false;
    }

    return true;
}

} // namespace reference
