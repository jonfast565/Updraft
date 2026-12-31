// +--------------------------------------------------------------------------------------------------+
// | File:        FetchPush.h                                                                         |
// | Description: fetch: a file into the machine's downloads folder.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Fetch.h"

#include <string>

// fetch: a file into the machine's downloads folder. Its identity is --sha256 and --size, or --from-file: a local copy.
class FetchPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

private:
    bool hashLocal(const std::string& path);

    updraft::fleet::Fetch m_fetch;
};
