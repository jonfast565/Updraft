// +--------------------------------------------------------------------------------------------------+
// | File:        RandomPool.h                                                                        |
// | Description: Random numbers for https connections on systems that have none of their own.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace updraft::legacy
{

// Random numbers for https connections on systems that have none of their own. Many small things nobody else knows are
// hashed together (BLAKE2b), and ChaCha20 makes the numbers from that. Never for keys that last: signing keys are made
// elsewhere (tools/oldsystems/check_no_keys.py). If it were guessed, someone could read a download, not change it: the
// publisher's signature and the SHA-256 do not depend on it.
class UPDRAFT_LEGACY_EXPORT RandomPool
{
public:
    static constexpr int kEnough = 1024; // timings that no rule foretold, counted as a quarter of a bit each

    void add(const void* data, std::size_t size); // worth nothing by itself

    void add(const std::string& s) { add(s.data(), s.size()); }

    template <class T>
    void number(T value)
    {
        add(&value, sizeof value);
    }

    void trust(const void* data, std::size_t size); // from the system's own random source
    // One more timing of something. It counts when it differs from the last one by an amount not seen just before.
    void timing(std::uint64_t ticks);
    // Times small pieces of work until there is enough; false when this clock is too coarse to tell anything.
    bool stir(const std::function<std::uint64_t()>& clock, int rounds = 200000);

    bool ready() const { return m_counted >= kEnough; }

    bool fill(void* to, std::size_t size); // false, and nothing written, until ready

private:
    using Key = std::array<unsigned char, 32>;
    Key m_key{};
    int m_counted = 0;
    std::uint64_t m_last = 0;
    std::array<std::uint64_t, 4> m_steps{}; // the latest differences
    std::size_t m_next = 0;
};

} // namespace updraft::legacy
