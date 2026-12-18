#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

int cmdFleet(const QStringList &args);   // fleet status --server URL --token T [--product P] [--channel C] [--stale-days N] [--json]

// GET <server>/admin/fleet; nullopt (and *error) when the server cannot be asked.
std::optional<QJsonObject> fetchFleetSummary(const QString &server, const QString &token, const QString &product, const QString &channel,
                                             int staleDays, QString *error);
// "newest 2.1.0: 40 attempts, 3 failed (7.5%)"; *above is set when the failure rate passes maxRate.
QString newestVersionLine(const QJsonObject &product, double maxRate, bool *above);
