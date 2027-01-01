// +--------------------------------------------------------------------------------------------------+
// | File:        OwnProduct.h                                                                        |
// | Description: This client as a product of its own: as soon as the catalogue grants its package it |
// |              is kept up to date, without a word in the settings.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "OwnChange.h"
#include "Record.h"
#include "updraft/legacy/Product.h"

namespace updraft::legacy
{

// This client as a product of its own: as soon as the catalogue grants its package it is kept up to date, without a
// word in the settings. What those say of a product that is this client counts instead. As OwnUpdate on the agent.
class OwnProduct
{
public:
    static constexpr const char* kId = "updraft";

    OwnProduct(Common& common, Record& record, const OwnChange& change)
        : m_common(common),
          m_record(record),
          m_change(change)
    {}

    void refresh(); // after the catalogue or the settings changed

private:
    bool wanted() const;
    static bool named(const Product& product); // the settings or a choice of a person say how it is kept

    Common& m_common;
    Record& m_record;
    const OwnChange& m_change;
};

} // namespace updraft::legacy
