#include "updraft/files/FileQueue.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <iterator>

namespace updraft::files
{

using base::Fs;
using base::Json;
using base::Time;
using namespace std::chrono_literals;

namespace
{

constexpr std::size_t kStored = 64 * 1024 * 1024;
constexpr std::size_t kMeasured = 16; // paths of an operation that are looked at to see whether it is small

} // namespace

FileQueue::FileQueue(Disk& disk, Options options)
    : m_disk(disk),
      m_options(std::move(options))
{
    if (const auto text = m_options.store.empty() ? std::nullopt : Fs::readFile(m_options.store, kStored))
    {
        // one that can't be read is set aside: what it says was asked for isn't guessed at
        const auto json = Json::parse(*text);
        if (!json || !m_book.load(*json, Time::now()))
        {
            Fs::writeFileAtomic(m_options.store + ".bad", *text, Fs::Access::Private);
        }
    }

    for (const std::string& half : m_book.sweep(Time::now()))
    {
        m_disk.remove(half);
    }

    m_began = m_book.revision();

    const int workers = std::clamp(m_options.atOnce, 1, 16) + 1;
    for (int i = 0; i < workers; ++i)
    {
        m_workers.emplace_back();
    }

    for (base::ThreadHandle& worker : m_workers)
    {
        const bool smallOnly = &worker == &m_workers.back();

        worker.start(
            [this, self = &worker, smallOnly]
            {
                work(self, smallOnly);
            });
    }

    const auto err = [this]
    {
        keepUp();
    };

    m_keeper.start(err);
}

FileQueue::~FileQueue()
{
    for (base::ThreadHandle& worker : m_workers)
    {
        worker.askToStop();
    }

    for (base::ThreadHandle& worker : m_workers)
    {
        worker.wait();
    }

    m_keeper.stop();
    keep();
}

void FileQueue::work(base::ThreadHandle* self, bool smallOnly)
{
    FileTurn turn(m_options.around);
    while (!self->stopping())
    {
        bool has = false;

        {
            const std::lock_guard lock(m_lock);

            has = turn.pick(&m_book, smallOnly);
        }

        if (!has)
        {
            self->waitForWake(60s);
            continue;
        }

        m_options.changed();

        for (bool goesOn = true; goesOn && !self->stopping();)
        {
            turn.work();

            {
                const std::lock_guard lock(m_lock);

                goesOn = turn.settle(&m_book);
            }

            if (!goesOn)
            {
                m_keeper.wakeUp();
            }
            else if (turn.idle())
            {
                self->waitForWake(500ms);
            }
        }

        m_options.changed();
        wakeAll(); // another one may have waited for this one
    }
}

void FileQueue::wakeAll()
{
    for (base::ThreadHandle& worker : m_workers)
    {
        worker.wakeUp();
    }
}

void FileQueue::wake()
{
    wakeAll();
}

// Where a transfer stood is read from the disk anyway, so a few seconds are often enough.
void FileQueue::keepUp()
{
    while (m_keeper.waitForWake(5s))
    {
        if (!m_keeper.sleepFor(100ms))
        {
            return;
        }

        keep();
    }
}

void FileQueue::flush()
{
    keep();
}

void FileQueue::keep()
{
    if (m_options.store.empty())
    {
        return;
    }

    const std::lock_guard writing(m_writing); // so that an older one never comes after a newer one
    std::string text;

    {
        const std::lock_guard lock(m_lock);

        if (m_book.revision() == m_kept)
        {
            return;
        }

        m_kept = m_book.revision();
        text = m_book.toJson().dump();
    }

    Fs::writeFileAtomic(m_options.store, text, Fs::Access::Private);
}

bool FileQueue::change(const std::function<bool(FileBook&)>& how)
{
    bool done = false;
    std::vector<std::string> halves;

    {
        const std::lock_guard lock(m_lock);

        done = how(m_book);
        halves = m_book.sweep(Time::now());
    }

    for (const std::string& half : halves)
    {
        m_disk.remove(half);
    }

    m_keeper.wakeUp();
    wakeAll();
    m_options.changed();
    return done;
}

void FileQueue::measure(Operation* op) const
{
    const bool known = op->kind == Operation::Kind::Send || op->kind == Operation::Kind::Delete;
    if (known || op->paths.size() > kMeasured)
    {
        return;
    }

    op->bytes = 0;

    for (const std::string& path : op->paths)
    {
        Entry e;

        if (!m_disk.look(path, &e).empty() || e.kind != Entry::Kind::File)
        {
            op->bytes = 0;
            return;
        }

        op->bytes += e.size;
    }
}

std::uint64_t FileQueue::add(Operation op)
{
    std::uint64_t number = 0;

    measure(&op);

    const auto how = [&](FileBook& book)
    {
        number = book.add(std::move(op), Time::now());
        return number != 0;
    };

    change(how);
    return number;
}

bool FileQueue::pause(std::uint64_t number)
{
    const auto how = [&](FileBook& book)
    {
        return book.pause(number, Time::now());
    };

    return change(how);
}

bool FileQueue::resume(std::uint64_t number)
{
    const auto how = [&](FileBook& book)
    {
        return book.resume(number, Time::now());
    };

    return change(how);
}

bool FileQueue::remove(std::uint64_t number)
{
    std::string half;

    const auto how = [&](FileBook& book)
    {
        return book.remove(number, Time::now(), &half);
    };

    const bool done = change(how);

    if (!half.empty())
    {
        m_disk.remove(half);
    }

    return done;
}

void FileQueue::back(const std::string& account)
{
    const auto how = [&](FileBook& book)
    {
        book.back(account, Time::now());
        return true;
    };

    change(how);
}

std::vector<FileBook::Row> FileQueue::rows(std::uint64_t since) const
{
    const std::lock_guard lock(m_lock);
    std::vector<FileBook::Row> out;

    const auto byRevision = [&](const FileBook::Row& row)
    {
        return row.revision > since;
    };

    std::ranges::copy_if(m_book.rows(), std::back_inserter(out), byRevision);
    return out;
}

std::uint64_t FileQueue::revision() const
{
    const std::lock_guard lock(m_lock);

    return m_book.revision();
}

bool FileQueue::busy() const
{
    const std::lock_guard lock(m_lock);

    const auto matches = [](const FileBook::Row& row)
    {
        return row.state == FileBook::State::Running || row.state == FileBook::State::Waiting;
    };

    return std::ranges::any_of(m_book.rows(), matches);
}

} // namespace updraft::files
