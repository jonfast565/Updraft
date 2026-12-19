#pragma once
#include "updraft/uds_runtime/Export.h"

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <memory>
#include <string>

#include "updraft/base/Json.h"

namespace updraft::uds {

struct RegValue {
    QString type = QStringLiteral("sz");   // sz | expand | dword | qword | multi | bin(base64)
    QString data;
};
// Snapshot of a key and its subkeys: lower-cased key path -> (lower-cased value name -> value).
using RegTree = QMap<QString, QMap<QString, RegValue>>;

// Strategy: the Windows registry (native, only when built with UPDRAFT_WINDOWS_SUPPORT) or a JSON file under the
// SystemContext root (sandboxes, tests, and non-Windows hosts running a Windows-targeted script).
class UPDRAFT_UDS_RUNTIME_EXPORT RegistryStore {
public:
    virtual ~RegistryStore() = default;
    virtual bool get(const QString &key, const QString &name, RegValue *out) = 0;
    virtual bool set(const QString &key, const QString &name, const RegValue &v, QString *err) = 0;
    virtual bool removeValue(const QString &key, const QString &name, QString *err) = 0;
    virtual bool keyExists(const QString &key) = 0;
    virtual RegTree snapshot(const QString &key) = 0;                 // key + subkeys
    virtual bool removeTree(const QString &key, QString *err) = 0;
    virtual bool restoreTree(const RegTree &tree, QString *err) = 0;
    virtual bool removeKeyIfEmpty(const QString &key) = 0;
};

// `sysRoot` empty = the real system. Returns nullptr (and *err) when no registry exists here.
UPDRAFT_UDS_RUNTIME_EXPORT std::unique_ptr<RegistryStore> openRegistry(const QString &sysRoot, QString *err);
// Canonical form "HKLM\Sub\Key" (hive validated, slashes normalised). Empty on invalid input.
UPDRAFT_UDS_RUNTIME_EXPORT QString makeRegKey(const QString &hive, const QString &subkey);

// Undo handler for the reg_value / reg_tree / service_remove kinds (called from Undo::apply).
UPDRAFT_UDS_RUNTIME_EXPORT std::string applyPlatformUndo(const base::Json &action, bool *handled);

} // namespace updraft::uds
