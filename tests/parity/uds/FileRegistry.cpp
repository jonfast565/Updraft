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
    const auto constFind = m_tree.constFind(key.toLower());

    if (constFind == m_tree.cend())
    {
        return false;
    }

    const auto otherConstFind = constFind->constFind(name.toLower());

    if (otherConstFind == constFind->cend())
    {
        return false;
    }

    if (out)
    {
        *out = *otherConstFind;
    }

    return true;
}

bool FileRegistry::removeValue(const QString& key, const QString& name, QString* err)
{
    const auto found = m_tree.find(key.toLower());
    if (found != m_tree.end())
    {
        found->remove(name.toLower());
    }

    return save(err);
}

bool FileRegistry::keyExists(const QString& key)
{
    const QString lower = key.toLower();
    for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
    {
        if (it.key() == lower || it.key().startsWith(lower + u'\\'))
        {
            return true;
        }
    }

    return false;
}

FileRegistry::RegTree FileRegistry::snapshot(const QString& key)
{
    RegTree out;

    const QString lower = key.toLower();
    for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
    {
        if (it.key() == lower || it.key().startsWith(lower + u'\\'))
        {
            out.insert(it.key(), it.value());
        }
    }

    return out;
}

bool FileRegistry::removeTree(const QString& key, QString* err)
{
    const QString lower = key.toLower();
    for (auto it = m_tree.begin(); it != m_tree.end();)
    {
        if (it.key() == lower || it.key().startsWith(lower + u'\\'))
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
    const QString lower = key.toLower();

    for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
    {
        if (it.key().startsWith(lower + u'\\') || (it.key() == lower && !it->isEmpty()))
        {
            return false;
        }
    }

    m_tree.remove(lower);
    return save(nullptr);
}

void FileRegistry::load()
{
    QFile file(m_path);

    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }

    const QJsonObject document = QJsonDocument::fromJson(file.readAll()).object();
    for (auto k = document.begin(); k != document.end(); ++k)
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
    QJsonObject object;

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

        object[k.key()] = vals;
    }

    QDir().mkpath(QFileInfo(m_path).absolutePath());

    QSaveFile file(m_path);

    if (!file.open(QIODevice::WriteOnly))
    {
        if (err)
        {
            *err = file.errorString();
        }

        return false;
    }

    file.write(QJsonDocument(object).toJson());

    if (!file.commit())
    {
        if (err)
        {
            *err = file.errorString();
        }

        return false;
    }

    return true;
}

} // namespace reference
