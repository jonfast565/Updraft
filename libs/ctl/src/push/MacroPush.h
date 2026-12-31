// +--------------------------------------------------------------------------------------------------+
// | File:        MacroPush.h                                                                         |
// | Description: macro --macro FILE: mouse and keyboard steps (docs/fleet-console.md).               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Macro.h"

#include <ostream>
#include <string>

// macro --macro FILE: mouse and keyboard steps (docs/fleet-console.md).
class MacroPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;
    int minutes() const override;
    void sayNext(const std::string& id, const Frame& frame, std::ostream& say) const override;

    static bool readFile(const std::string& file, updraft::fleet::Macro* m); // says on stderr what is wrong

private:
    updraft::fleet::Macro m_macro;
};
