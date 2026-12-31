// +--------------------------------------------------------------------------------------------------+
// | File:        CollectedFiles.h                                                                    |
// | Description: What a machine sent back for a collect command, sealed to whoever approved it.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/keys/ApprovalKey.h"

#include "updraft/bundle/BundleReader.h"
#include "updraft/keys/KeyRef.h"

#include <QImage>
#include <QList>

#include <optional>

namespace updraft::fleet_ui
{

// What a machine sent back for a collect command, sealed to whoever approved it.
class UPDRAFT_FLEET_FORMS_EXPORT CollectedFiles
{
public:
    using Pictures = QList<std::pair<QString, QImage>>;
    QString command;
    QString machine;
    QByteArray sealed;                    // the command's "file" output, joined
    std::vector<std::string> machineKeys; // QtFleetClient::machineKeys: whose signature counts
    // With `key`; a saved one stands for every key saved here. nullopt and *why when none of them opens it.
    std::optional<bundle::BundleReader::Bundle> open(const keys::KeyRef& key, QString* why) const;
    static Pictures picturesIn(const bundle::BundleReader::Bundle& opened); // the VM screens, by VM
    static QString suggestedPath(const QString& machine);
    static QString save(const bundle::BundleReader::Bundle& b,
                        const QString& path); // readable only by its owner; why not, or ""

private:
    static constexpr int kMaxSide = 8192;

    static std::vector<std::string> one(const keys::ApprovalKey& k, std::string* why);
};

} // namespace updraft::fleet_ui
