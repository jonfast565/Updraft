#include "EnvBlock.h"

#include "updraft/base/Environment.h"

#include <cstdlib>

namespace updraft::base
{

EnvBlock::EnvBlock(const Environment* env)
{
    if (!env)
    {
        return;
    }

    m_entries = env->entries();

    for (std::string& e : m_entries)
    {
        m_ptrs.push_back(e.data());
    }

    m_ptrs.push_back(nullptr);
}

} // namespace updraft::base
