#include "BuiltinOps.h"

namespace updraft::uds {

void OpRegistry::add(const QString &name, OpImpl impl) { m_ops.insert(name.toLower(), std::move(impl)); }

const OpImpl *OpRegistry::find(const QString &name) const
{
    const auto it = m_ops.constFind(name.toLower());
    return it == m_ops.cend() ? nullptr : &*it;
}

QStringList OpRegistry::names() const { return m_ops.keys(); }

OpRegistry OpRegistry::builtin()
{
    OpRegistry r;
    for (const Module &m : {Module(registerCoreOps), Module(registerFileOps), Module(registerTextOps), Module(registerProcOps), Module(registerEnvOps), Module(registerPlatformOps)})
        r.addModule(m);
    return r;
}

const OpRegistry &OpRegistry::shared()
{
    static const OpRegistry r = builtin();
    return r;
}

} // namespace updraft::uds
