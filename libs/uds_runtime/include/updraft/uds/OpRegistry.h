// +--------------------------------------------------------------------------------------------------+
// | File:        OpRegistry.h                                                                        |
// | Description: Registry of op implementations (GoF Registry/Strategy).                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"
#include "updraft/uds_runtime/Export.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace updraft::uds
{

using OpImpl = std::function<OpOutcome(OpEnv&, const OpArgs&)>;

// Registry of op implementations (GoF Registry/Strategy). The engine looks ops up by name, so new op families
// (registry, shortcuts, services...) are added by registering a module — no engine change (Open/Closed).
class UPDRAFT_UDS_RUNTIME_EXPORT OpRegistry
{
public:
    using Module = std::function<void(OpRegistry&)>;
    void add(const std::string& name, OpImpl impl); // case-insensitive

    void addModule(const Module& m) { m(*this); }

    const OpImpl* find(const std::string& name) const;
    std::vector<std::string> names() const; // lower case, sorted
    // Process-wide default: all built-in ops. Extension libraries may add to a copy (OpRegistry is a value type).
    static OpRegistry builtin();
    static const OpRegistry& shared();

private:
    std::map<std::string, OpImpl> m_ops;
};

} // namespace updraft::uds
