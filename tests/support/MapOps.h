// +--------------------------------------------------------------------------------------------------+
// | File:        MapOps.h                                                                            |
// | Description: Looking up values with a default, and listing keys and values of maps, as QMap      |
// |              does.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <vector>

namespace updraft::test
{

class MapOps
{
public:
    template <typename M, typename K>
    static typename M::mapped_type value(const M& m, const K& k, const typename M::mapped_type& def = {})
    {
        const auto it = m.find(k);

        return it == m.end() ? def : it->second;
    }

    template <typename M>
    static std::vector<typename M::key_type> keys(const M& m)
    {
        std::vector<typename M::key_type> out;

        for (const auto& kv : m)
        {
            out.push_back(kv.first);
        }

        return out;
    }

    template <typename M>
    static std::vector<typename M::mapped_type> values(const M& m)
    {
        std::vector<typename M::mapped_type> out;

        for (const auto& kv : m)
        {
            out.push_back(kv.second);
        }

        return out;
    }
};

} // namespace updraft::test
