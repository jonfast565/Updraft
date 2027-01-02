#include "updraft/file_post/FilePost.h"

#include "PersonShelf.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/files/CodeWords.h"
#include "updraft/files/Courier.h"
#include "updraft/files/Disk.h"
#include "updraft/files/Latch.h"
#include "updraft/files/Names.h"
#include "updraft/files/Parcel.h"
#include "updraft/files/ParcelIn.h"
#include "updraft/files/ParcelOut.h"
#include "updraft/files/Reach.h"
#include "updraft/files/Task.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <algorithm>
#include <chrono>
#include <set>
#include <utility>

namespace updraft::file_post
{

using base::Crypto;
using files::Courier;
using files::Operation;
using files::Parcel;
using files::ParcelIn;
using files::ParcelOut;
using files::Task;
using Turn = Task::Turn;

namespace
{

constexpr std::chrono::milliseconds kLook{ 200 }; // for somebody who wants it to stop
constexpr std::chrono::seconds kPause{ 3 };
constexpr int kBreaks = 20; // one after the other, before it gives up
constexpr int kMostFolders = 1000;

} // namespace

// One operation from its beginning to its end, on this thread: the files and the line to the server take turns.
class FilePost::Run : public Courier
{
public:
    Run(const Place& place, const Host& host, const std::string& path)
        : m_host(host),
          m_disk(files::Disk::here(false)),
          m_reach(*m_disk, {}, {}),
          m_http(m_loop),
          m_shelf(std::make_shared<PersonShelf>(m_http, place, path))
    {}

    std::shared_ptr<Incoming> incoming(const Operation&) override { return parcelIn(); }

    std::shared_ptr<Outgoing> outgoing(const Operation&) override
    {
        const auto lock = [this](const std::string&)
        {
            return ParcelOut::Lock
            {
                key,
                {}
            };
        };

        m_out = std::make_shared<ParcelOut>(ParcelOut::To
        {
            m_latch,
            m_shelf,
            lock,
            waker()
        });
        return m_out;
    }

    // "" or why not, for people.
    std::string run(const Operation& op)
    {
        for (int breaks = 0; breaks < kBreaks;)
        {
            const std::uint64_t before = m_most;

            const Turn turn = once(op);
            if (turn != Turn::Away)
            {
                return m_why;
            }

            breaks = m_most > before ? 0 : breaks + 1;

            if (!rest())
            {
                return kCancelled;
            }
        }

        return "The fleet server does not answer.";
    }

    // What the parcel has at its top; empty with the reason.
    std::set<std::string> tops(std::string* why)
    {
        const auto parcel = parcelIn();
        std::vector<files::Item> items;
        std::string code;
        Got got = Got::Later;

        while ((got = parcel->items(&items, &code)) == Got::Later && !stopped())
        {
            wait(kLook);
        }

        *why = stopped() ? std::string(kCancelled) : got == Got::Yes ? "" : wordsOf(got == Got::Away ? "" : code);

        std::set<std::string> out;

        for (const files::Item& item : items)
        {
            out.insert(item.path.substr(0, item.path.find('/')));
        }

        return out;
    }

    void drop()
    {
        const auto done = [this](const files::Shelf::Answer&)
        {
            m_loop.stop();
        };

        m_shelf->drop(done);
        wait(kPause);
    }

    std::uint64_t size() const { return m_out ? m_out->size() : 0; }

    std::string key;
    std::uint64_t takes = 0; // the size of what is taken

private:
    std::shared_ptr<ParcelIn> parcelIn()
    {
        return std::make_shared<ParcelIn>(ParcelIn::From
        {
            m_latch,
            m_shelf,
            key,
            takes,
            waker()
        });
    }

    std::function<void()> waker()
    {
        return [this]
        {
            m_loop.stop(); // the run below
        };
    }

    Turn once(const Operation& op)
    {
        const Task::Around around
        {
            *m_disk,
            m_reach,
            std::shared_ptr<Courier>(std::shared_ptr<void>(), this),
            0,
            true
        };

        const auto task = Task::make(around, op, m_again);

        m_again = true;

        for (;;)
        {
            if (stopped())
            {
                task->drop();
                m_why = kCancelled;
                return Turn::Done;
            }

            const Turn turn = task->run();

            tell(task->progress());

            if (m_shelf->full())
            {
                task->drop();
                m_why = "The fleet server has no room for these files.";
                return Turn::Done;
            }

            if (turn == Turn::Done)
            {
                m_why = task->code() == "refused" && !m_shelf->said().empty()
                            ? wordsOf(task->code()) + " It says: " + m_shelf->said()
                            : ended(*task);
            }

            if (turn == Turn::Done || turn == Turn::Away)
            {
                return turn;
            }

            wait(turn == Turn::Later ? kLook : std::chrono::milliseconds(0)); // the line gets its turn, too
        }
    }

    static std::string ended(const Task& task)
    {
        if (task.code().empty() || task.code() == "links-left")
        {
            return {};
        }

        const std::string name = files::Names::last(task.detail());

        return (name.empty() ? "" : name + ": ") + wordsOf(task.code());
    }

    static std::string wordsOf(const std::string& code)
    {
        const std::string words = files::CodeWords::of(code);

        return code.empty() ? "The fleet server does not answer." : words.empty() ? code : words;
    }

    bool stopped() const { return m_host.cancelled && m_host.cancelled(); }

    void tell(const files::Progress& progress)
    {
        m_most = std::max(m_most, progress.bytes + progress.items);

        if (m_host.progress && !(progress == m_told))
        {
            m_told = progress;
            m_host.progress(progress);
        }
    }

    void wait(std::chrono::milliseconds longest)
    {
        const auto over = [this]
        {
            m_loop.stop();
        };

        const auto timer = m_loop.after(longest, over);

        m_loop.run();
        m_loop.cancel(timer);
    }

    bool rest() // false: it is not wanted any more
    {
        const auto until = std::chrono::steady_clock::now() + kPause;
        while (std::chrono::steady_clock::now() < until && !stopped())
        {
            wait(kLook);
        }

        return !stopped();
    }

    const Host& m_host;
    std::unique_ptr<files::Disk> m_disk;
    files::Reach m_reach;
    std::shared_ptr<files::Latch> m_latch = std::make_shared<files::Latch>(); // there is only this thread
    io::EventLoop m_loop;
    io::CurlHttpClient m_http;
    std::shared_ptr<PersonShelf> m_shelf;
    std::shared_ptr<ParcelOut> m_out;
    files::Progress m_told;
    std::uint64_t m_most = 0;
    std::string m_why;
    bool m_again = false;
};

FilePost::FilePost(Place place, Host host)
    : m_place(std::move(place)),
      m_host(std::move(host))
{
    while (m_place.server.ends_with('/'))
    {
        m_place.server.pop_back();
    }
}

base::Result<FilePost::Left> FilePost::leave(const std::vector<std::string>& paths) const
{
    Left left;
    Operation op;
    std::set<std::string> names;

    op.kind = Operation::Kind::Get;
    op.paths = paths;

    for (const std::string& path : paths)
    {
        left.names.push_back(files::Names::last(path));

        if (!names.insert(left.names.back()).second)
        {
            return base::Error
            {
                base::Error::Kind::Parse,
                "Two of them are called " + left.names.back() + "."
            };
        }
    }

    left.parcel = Crypto::toHex(Crypto::randomBytes(16));
    left.key = Crypto::randomBytes(Parcel::kKey);

    Run run(m_place, m_host, PersonShelf::leaving(left.parcel));

    run.key = left.key;

    if (const std::string why = run.run(op); !why.empty())
    {
        run.drop();

        return base::Error
        {
            base::Error::Kind::Io,
            why
        };
    }

    left.size = run.size();
    return left;
}

void FilePost::drop(const std::string& parcel) const
{
    Run(m_place, m_host, PersonShelf::leaving(parcel)).drop();
}

std::string FilePost::take(const Waiting& parcel, const std::string& folder) const
{
    Run run(m_place, m_host, PersonShelf::taking(parcel.command, parcel.machine));
    Operation op;
    std::string why;

    run.key = parcel.key;
    run.takes = parcel.size;

    const auto tops = run.tops(&why);

    if (!why.empty() || tops.empty())
    {
        return why.empty() ? "There is nothing in it." : why;
    }

    op.kind = Operation::Kind::Send;
    op.paths.assign(tops.begin(), tops.end());
    op.to = folder;
    return run.run(op);
}

std::string FilePost::folderFor(const std::string& machine, const std::string& in)
{
    const auto disk = files::Disk::here(false);
    std::string name;

    for (const char c : machine)
    {
        name += c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < ' ' ? '_' : c;
    }

    name = disk->fitting(name.empty() || name == "." || name == ".." ? "machine" : name);

    for (int i = 1; i <= kMostFolders; ++i)
    {
        const std::string path = files::Names::join(in, i == 1 ? name : name + " " + std::to_string(i));
        if (const std::string why = disk->makeFolder(path); why != "exists")
        {
            return why.empty() ? path : std::string();
        }
    }

    return {};
}

} // namespace updraft::file_post
