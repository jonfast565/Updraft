// +--------------------------------------------------------------------------------------------------+
// | File:        HeldDisk.h                                                                          |
// | Description: This computer's disk with one folder that has no end until somebody lets go of it:  |
// |              what goes on beside it can be tried without a million files.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Disk.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// This computer's disk with one folder that has no end until somebody lets go of it: what goes on beside it can be
// tried without a million files.
class HeldDisk : public updraft::files::Disk
{
public:
    HeldDisk(std::unique_ptr<Disk> disk, std::string folder)
        : m_disk(std::move(disk)),
          m_folder(std::move(folder))
    {}

    void letGo() { m_held = false; }

    bool reading() const { return m_reading > 0; }

    std::string list(const std::string& folder, std::vector<updraft::files::Entry>* out,
                     const Sieve& sieve) const override
    {
        if (folder != m_folder)
        {
            return m_disk->list(folder, out, sieve);
        }

        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        bool stopped = false;
        updraft::files::Entry one;

        one.name = "one of many";

        ++m_reading;

        while (m_held && !stopped && std::chrono::steady_clock::now() < end)
        {
            stopped = sieve && sieve(one) == Take::Stop;

            if (++m_seen % 1000 == 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }

        --m_reading;
        return stopped ? std::string() : m_disk->list(folder, out, sieve);
    }

    std::vector<updraft::files::Entry> roots() const override { return m_disk->roots(); }

    bool searched(const std::string& folder) const override { return m_disk->searched(folder); }

    std::string look(const std::string& path, updraft::files::Entry* out) const override
    {
        return m_disk->look(path, out);
    }

    std::string inspect(const std::string& path, updraft::files::Entry* out,
                        updraft::files::Facts* facts) const override
    {
        return m_disk->inspect(path, out, facts);
    }

    std::vector<updraft::files::Entry::Id> way(const std::string& path) const override { return m_disk->way(path); }

    std::unique_ptr<Source> open(const std::string& path, std::string* why) const override
    {
        return m_disk->open(path, why);
    }

    std::unique_ptr<Sink> fill(const std::string& path, bool goOn, std::string* why) override
    {
        return m_disk->fill(path, goOn, why);
    }

    std::string settle(const std::string& filled, const std::string& path, bool replace, std::int64_t changed,
                       const std::string& like) override
    {
        return m_disk->settle(filled, path, replace, changed, like);
    }

    std::string makeFolder(const std::string& path) override { return m_disk->makeFolder(path); }

    std::string rename(const std::string& from, const std::string& to) override { return m_disk->rename(from, to); }

    std::string remove(const std::string& path) override { return m_disk->remove(path); }

    std::int64_t freeBytes(const std::string& path) const override { return m_disk->freeBytes(path); }

    std::vector<std::string> fixed() const override { return m_disk->fixed(); }

private:
    std::unique_ptr<Disk> m_disk;
    std::string m_folder;
    mutable std::atomic<int> m_reading = 0;
    mutable std::size_t m_seen = 0;
    std::atomic<bool> m_held = true;
};
