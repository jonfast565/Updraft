// +--------------------------------------------------------------------------------------------------+
// | File:        TransfersQuickBench.h                                                               |
// | Description: The console with machines that say what they do with files.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptWorld.h"
#include "updraft/files/Listed.h"
#include "updraft/fleet_ui/RolloutsDesk.h"

using namespace updraft;
using namespace updraft::fleet_ui;

// The console with machines that say what they do with files.
struct TransfersQuickBench : test::ScriptWorld
{
    using Kind = files::Operation::Kind;
    using State = files::FileBook::State;

    TransfersDesk* d = nullptr;

    TransfersQuickBench();

    static FleetServer::Options withShelf();

    static files::Listed one(std::uint64_t number, Kind kind, State state, const std::string& path,
                             std::uint64_t bytes = 0, std::uint64_t of = 0);
    // A report of the machine: its queue, sealed to the person here, or to somebody else.
    void tells(const std::string& machine, const std::vector<files::Listed>& all, bool toMe = true) const;

    void sendFiles(const fleet::Command& job); // from here, as a person approves it

    static QVariantMap row(const TransfersDesk* of, const QString& key);

    QVariantMap row(const QString& key) const { return row(d, key); }

    QString line(const QString& key) const { return row(key)["line"].toString(); }

    base::Json newest() const; // the command that was sent last
};
