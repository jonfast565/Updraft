// +--------------------------------------------------------------------------------------------------+
// | File:        FileRegistry.h                                                                      |
// | Description: A Qt reference of the registry kept in a JSON file, compared with the standard C++  |
// |              one.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RegValue.h"
#include "RegistryStore.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/RegistryStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTemporaryDir>
#include <doctest/doctest.h>
#include <cmath>
#include <cstring>
#include <QtCore>
#include <QString>

namespace reference
{

class FileRegistry : public RegistryStore
{
    using RegTree = QMap<QString, QMap<QString, RegValue>>;

public:
    explicit FileRegistry(QString root)
        : m_path(root + QStringLiteral("/registry.json"))
    {
        load();
    }

    bool get(const QString& key, const QString& name, RegValue* out) override;

    bool set(const QString& key, const QString& name, const RegValue& v, QString* err) override
    {
        m_tree[key.toLower()][name.toLower()] = v;
        return save(err);
    }

    bool removeValue(const QString& key, const QString& name, QString* err) override;

    bool keyExists(const QString& key) override;

    RegTree snapshot(const QString& key) override;

    bool removeTree(const QString& key, QString* err) override;

    bool restoreTree(const RegTree& tree, QString* err) override
    {
        for (auto it = tree.cbegin(); it != tree.cend(); ++it)
        {
            m_tree[it.key()] = it.value();
        }

        return save(err);
    }

    bool removeKeyIfEmpty(const QString& key) override;

private:
    void load();

    bool save(QString* err);

    QString m_path;
    RegTree m_tree;
};

} // namespace reference
