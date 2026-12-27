#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// How far a piece of work is, counted in bytes, told to the host as a part of 100.
class UPDRAFT_LEGACY_EXPORT Progress
{
public:
    // It takes the bar from `from` to `to`.
    Progress(Host& host, std::int64_t total, int from = 0, int to = 100)
        : m_host(host),
          m_total(total),
          m_from(from),
          m_to(to)
    {}

    void add(std::int64_t bytes) { reach(m_done + bytes); }

    void reach(std::int64_t bytes);

    std::int64_t done() const { return m_done; }

    // `in`, telling how much of it was read.
    static std::unique_ptr<Stream> counted(Host& host, std::unique_ptr<Stream> in, std::int64_t total, int from = 0,
                                           int to = 100);

private:
    Host& m_host;
    std::int64_t m_total, m_done = 0;
    int m_from, m_to, m_said = -1;
};

// What a window shows of the work: a bar for the package of the moment, and one for all of them when there are several.
class UPDRAFT_LEGACY_EXPORT Bars
{
public:
    // Each returns true when something is new.
    bool working(const std::string& what); // "" = the same as before
    bool progress(int percent);

    void step(const Step& step) { m_step = step; }

    const std::string& text() const { return m_text; }

    int percent() const { return m_percent; } // of 100, -1 = nobody knows

    bool several() const { return m_step.of > 1; }

    int all() const;          // of all packages, of 100
    std::string said() const; // "Installing Fonts 2.0 (2 of 5)... 42%"

    std::string ini() const;
    static std::optional<Bars> read(std::string_view ini); // only a whole one: somebody may be writing it right now

    bool operator==(const Bars& o) const { return ini() == o.ini(); }

private:
    std::string m_text;
    int m_percent = -1;
    Step m_step;
};

// What a client is doing, in a small file for a window in a program of its own: Contents::readProgress. Gone when the work is.
class UPDRAFT_LEGACY_EXPORT ProgressFile
{
public:
    ProgressFile(Host& host, std::string path)
        : m_host(host),
          m_path(std::move(path))
    {}

    ~ProgressFile();
    ProgressFile(const ProgressFile&) = delete;
    ProgressFile& operator=(const ProgressFile&) = delete;

    void working(const std::string& what); // "" = the same as before

    void step(const Step& step) { m_bars.step(step); }

    void progress(int percent); // written once a second at most: an old disk has other things to do

private:
    void write();
    Host& m_host;
    std::string m_path;
    Bars m_bars;
    std::int64_t m_when = -1;
    bool m_written = false;
};

} // namespace updraft::legacy
