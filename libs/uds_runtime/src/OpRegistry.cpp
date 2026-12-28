#include "BuiltinOps.h"

#include "updraft/base/Text.h"

namespace updraft::uds
{

void OpRegistry::add(const std::string& name, OpImpl impl)
{
    m_ops[base::Text::lowerUnicode(name)] = std::move(impl);
}

const OpImpl* OpRegistry::find(const std::string& name) const
{
    const auto it = m_ops.find(base::Text::lowerUnicode(name));

    return it == m_ops.end() ? nullptr : &it->second;
}

std::vector<std::string> OpRegistry::names() const
{
    std::vector<std::string> out;

    for (const auto& [name, impl] : m_ops)
    {
        out.push_back(name);
    }

    return out;
}

OpRegistry OpRegistry::builtin()
{
    OpRegistry registry;

    for (const Module& m :
         {
             Module(registerCoreOps), Module(registerFileOps), Module(registerTextOps), Module(registerProcOps),
             Module(registerEnvOps), Module(registerRegistryOps), Module(registerSystemOps), Module(registerServiceOps),
             Module(registerFileAssocOps), Module(registerPlatformOps)
         })
    {
        registry.addModule(m);
    }

    return registry;
}

const OpRegistry& OpRegistry::shared()
{
    static const OpRegistry registry = builtin();

    return registry;
}

} // namespace updraft::uds
