// +--------------------------------------------------------------------------------------------------+
// | File:        PlaceOffers.h                                                                       |
// | Description: Choosing for whom else something is set: what there is of a kind, as far as the     |
// |              search finds it.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SettingPlaces.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QString>
#include <QVariantMap>

#include <map>

namespace updraft::fleet_ui
{

class ConsoleCore;

// Choosing for whom else something is set: what there is of a kind, as far as the search finds it.
class PlaceOffers
{
public:
    PlaceOffers(ConsoleCore* core, const SettingPlaces& places);

    RowsModel* rows() { return &m_rows; }

    int kind() const { return m_kind; }

    bool setKind(int kind); // false: nothing changes

    QString search() const { return m_search; }

    bool setSearch(const QString& search);
    void show();
    QString none() const; // why there is nothing

private:
    using Offers = std::map<QString, QVariantMap>; // by key, each once

    void add(Offers* found, const SettingPlaces::Place& place, const QString& text,
             const QString& line) const; // if the search finds it
    void categories(Offers* found) const;
    void groups(Offers* found) const;
    void machines(Offers* found) const;

    ConsoleCore* m_core;
    const SettingPlaces& m_places;
    RowsModel m_rows;
    QString m_search;
    int m_kind;
};

} // namespace updraft::fleet_ui
