// +--------------------------------------------------------------------------------------------------+
// | File:        RegistryStore.h                                                                     |
// | Description: What the Qt reference of a registry can do: read, write, remove, snapshot and       |
// |              restore keys.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RegValue.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/RegistryStore.h"

#include <QMap>
#include <doctest/doctest.h>
#include <cstring>
#include <QtCore>

namespace reference
{

struct RegistryStore
{
    using RegTree = QMap<QString, QMap<QString, RegValue>>;

    virtual ~RegistryStore() = default;
    virtual bool get(const QString& key, const QString& name, RegValue* out) = 0;
    virtual bool set(const QString& key, const QString& name, const RegValue& v, QString* err) = 0;
    virtual bool removeValue(const QString& key, const QString& name, QString* err) = 0;
    virtual bool keyExists(const QString& key) = 0;
    virtual RegTree snapshot(const QString& key) = 0;
    virtual bool removeTree(const QString& key, QString* err) = 0;
    virtual bool restoreTree(const RegTree& tree, QString* err) = 0;
    virtual bool removeKeyIfEmpty(const QString& key) = 0;
};

} // namespace reference
