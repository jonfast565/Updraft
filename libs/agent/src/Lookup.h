// +--------------------------------------------------------------------------------------------------+
// | File:        Lookup.h                                                                            |
// | Description: A map entry, or a default-made value when the key is absent (QHash::value).         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::agent
{

// A map entry, or a default-made value when the key is absent (QHash::value).
struct Lookup
{
    template <class M>
    static typename M::mapped_type value(const M& m, const typename M::key_type& k)
    {
        const auto it = m.find(k);

        return it == m.end() ? typename M::mapped_type{} : it->second;
    }
};

} // namespace updraft::agent
