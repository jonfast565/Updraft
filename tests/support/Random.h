// +--------------------------------------------------------------------------------------------------+
// | File:        Random.h                                                                            |
// | Description: Random numbers from a seed, with the interface of QRandomGenerator.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace updraft::test
{

class Random
{
public:
    explicit Random(std::uint32_t seed = 1)
    {
        std::seed_seq s{ seed };

        m_mt.seed(s);
    }

    static Random* global()
    {
        thread_local Random otherRandom(std::random_device{}());

        return &otherRandom;
    }

    static Random securelySeeded() { return Random(std::random_device{}()); }

    std::uint32_t generate() { return std::uint32_t(m_mt()); }

    std::uint64_t generate64()
    {
        const std::uint64_t lo = generate();

        return lo | (std::uint64_t(generate()) << 32);
    }

    double generateDouble() { return double(generate64() >> 11) / double(std::uint64_t(1) << 53); }

    // `count` values from generate(), as QRandomGenerator::fillRange writes them.
    void fillRange(std::uint32_t* buffer, std::ptrdiff_t count)
    {
        for (std::ptrdiff_t i = 0; i < count; ++i)
        {
            buffer[i] = generate();
        }
    }

    std::uint32_t bounded(std::uint32_t highest) { return std::uint32_t((std::uint64_t(generate()) * highest) >> 32); }

    int bounded(int highest) { return int(bounded(std::uint32_t(highest))); }

    int bounded(int lowest, int highest) { return bounded(highest - lowest) + lowest; }

    std::int64_t bounded(std::int64_t highest) { return std::int64_t(generate64() % std::uint64_t(highest)); }

    std::int64_t bounded(std::int64_t lowest, std::int64_t highest) { return bounded(highest - lowest) + lowest; }

    std::uint32_t bounded(std::uint32_t lowest, std::uint32_t highest) { return bounded(highest - lowest) + lowest; }

    double bounded(double highest) { return generateDouble() * highest; }

    std::int64_t bounded(std::size_t highest) { return bounded(std::int64_t(highest)); } // a std container size

private:
    std::mt19937 m_mt;
};

} // namespace updraft::test
