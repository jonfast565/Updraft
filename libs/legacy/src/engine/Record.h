// +--------------------------------------------------------------------------------------------------+
// | File:        Record.h                                                                            |
// | Description: Writes down how an install ended, for the window and the fleet server.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Offer.h"
#include "updraft/base/Result.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Product.h"

#include <string>

namespace updraft::legacy
{

// Writes down how an install ended, for the window and the fleet server.
class Record
{
public:
    explicit Record(Common& common);

    bool remember(const Product& product, Attempt::Result result, const base::Version& version,
                  const std::string& message, std::string* why);
    bool finished(const Product& product, const Offer& offer, bool restart, const std::string& failed,
                  std::string* why);
    void settleSelf(const Product& product);

private:
    void tellEnd(const Product& product, const Attempt& attempt, const std::string& from);

    Common& m_common;
};

} // namespace updraft::legacy
