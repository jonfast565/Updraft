#include "updraft/session_ui/DiskDesk.h"

#include "disk/DiskMay.h"
#include "disk/DiskOrders.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/files/Names.h"
#include "updraft/files/Places.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/session_ui/ManageDesk.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QProcess>

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;
using files::Listed;
using files::Names;
using files::Operation;
using Kind = Operation::Kind;

class DiskDesk::Around : public DiskHost
{
public:
    explicit Around(DiskDesk& desk)
        : m_desk(desk)
    {}

    bool live() const override { return m_desk.m_live; }

    const files::Messages::Welcome& welcome() const override { return m_desk.m_welcome; }

    const DiskFolder& folder() const override { return m_desk.m_folder; }

    QString machineName() const override { return m_desk.m_name; }

    void say(const QString& text, int tone) override { m_desk.say(text, tone); }

    SureDesk& question() override { return *m_desk.sure(); }

    void changed() override { emit m_desk.changed(); }

    void there(const std::vector<std::string>& paths,
               std::function<void(const std::vector<std::string>&)> then) override
    {
        m_desk.there(paths, std::move(then));
    }

    void add(const Operation& op, const std::vector<std::string>& mine) override { m_desk.add(op, mine); }

    std::uint32_t measure(const std::vector<std::string>& paths) override { return m_desk.m_session->measure(paths); }

private:
    DiskDesk& m_desk;
};

// A file for each machine, whose name says nothing about it.
std::string DiskDesk::storeOf(const QString& folder, const QString& machine)
{
    const QByteArray name = QCryptographicHash::hash(machine.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);

    return folder.isEmpty() ? std::string() : (folder + u'/' + QString::fromLatin1(name) + ".json").toStdString();
}

DiskDesk::DiskDesk(ConsoleCore* core, const QString& machine, const QString& machineName, const QString& store,
                   QSettings* settings, QObject* parent)
    : SessionDesk(
          fleet::CommandAction::Files, core, machine, machineName, settings,
          {
              tr("Its disks, live."),
              tr("The machine's owner must have allowed it. The machine gets a request approved with your key, and tells whoever sits there. Its history says what you got, sent, "
                 "copied, moved and deleted. The fleet server sees no names and no files."),
              tr("Connect"),
              {}
          },
          parent),
      m_transfers({ storeOf(store, machine), 0, [] {} }),
      m_folder(
          [this](const files::Messages::Page& question)
          {
              return page(question);
          }),
      m_tree(
          [this](const files::Messages::Page& question)
          {
              return page(question);
          }),
      m_inspector(
      {
          [this](const std::string& path)
          {
              return m_session ? m_session->inspect(path) : 0;
          },
          [this](const std::string& path, std::uint64_t at, std::uint32_t most)
          {
              return m_session ? m_session->peek(path, at, most) : 0;
          },
      }),
      m_naming(
          m_folder,
          [this](const Operation& op)
          {
              add(op);
          },
          [this](const std::string& path)
          {
              auto then = [this, path](const std::vector<std::string>& is)
              {
                  m_naming.known(path, !is.empty());
              };

              there({ path }, std::move(then));
          }),
      m_around(std::make_unique<Around>(*this)),
      m_may(std::make_unique<DiskMay>(*m_around)),
      m_orders(std::make_unique<DiskOrders>(*m_around, *m_may))
{
    Choose choose;

    choose.files = []
    {
        return QFileDialog::getOpenFileNames(nullptr, tr("Files to send"));
    };

    choose.folder = [](const QString& title)
    {
        return QFileDialog::getExistingDirectory(nullptr, title);
    };

    setChoose(std::move(choose));

    const auto ask = [this](const Listed& one)
    {
        DiskQueue::Here here;

        if (!one.mine || !one.command.empty() || (one.kind != Kind::Get && one.kind != Kind::Send))
        {
            return here;
        }

        here.problem = DiskWords::reason(QString::fromStdString(m_transfers.problem(one.number)));

        if (one.kind == Kind::Get && one.state == files::FileBook::State::Done)
        {
            for (const std::string& path : m_transfers.places(one.number))
            {
                here.places << QString::fromStdString(path);
            }
        }

        return here;
    };

    m_queue.setHere(ask);

    m_tick.setInterval(1000);
    m_again.setInterval(300);
    m_again.setSingleShot(true);
    connect(&m_tick, &QTimer::timeout, this, &DiskDesk::showStats);
    connect(&m_again, &QTimer::timeout, this, &DiskDesk::refresh);
    connect(&m_folder, &DiskFolder::changed, this, &DiskDesk::changed);
    connect(&m_folder, &DiskFolder::changed, this, &DiskDesk::look);
    connect(&m_inspector, &DiskInspector::changed, this, &DiskDesk::changed);

    const auto onChanged = [this]
    {
        m_tree.setHidden(m_folder.hidden());
    };

    connect(&m_folder, &DiskFolder::changed, &m_tree, onChanged);

    const auto onRead = [this]
    {
        m_tree.again(m_folder.path().toStdString());
    };

    connect(&m_folder, &DiskFolder::read, &m_tree, onRead);
}

DiskDesk::~DiskDesk()
{
    newTurn();
}

void DiskDesk::setChange(bool on)
{
    m_askChange = on;
    emit changed();
}

fleet::BuiltCommand DiskDesk::command(const fleet::SessionGrant& common, std::int64_t lastSerial)
{
    fleet::FilesGrant grant;

    static_cast<fleet::SessionGrant&>(grant) = common;
    grant.change = m_askChange;
    return fleet::CommandBuilder::buildFiles(grant, m_machine.toStdString(), base::Time::now(), lastSerial,
                                             waitMinutes());
}

DiskDesk::Viewer::Events DiskDesk::events()
{
    const int turn = this->turn();
    Viewer::Events events;

    events.answered = [this, turn](const std::string& key, const std::string& code, bool known)
    {
        auto when = [this, key, code, known]
        {
            onAnswered(key, code, known);
        };

        later(turn, std::move(when));
    };

    events.welcome = [this, turn](const files::Messages::Welcome& welcome)
    {
        auto when = [this, welcome]
        {
            onWelcome(welcome);
        };

        later(turn, std::move(when));
    };

    events.paged = [this, turn](const files::Messages::Paged& page, const std::string& code)
    {
        auto when = [this, page, code]
        {
            onPaged(page, QString::fromStdString(code));
        };

        later(turn, std::move(when));
    };

    events.present = [this, turn](const files::Messages::Present& present)
    {
        auto when = [this, present]
        {
            onPresent(present);
        };

        later(turn, std::move(when));
    };

    events.measured = [this, turn](const files::Messages::Measured& measured, const std::string& code)
    {
        auto when = [this, measured, code]
        {
            m_orders->onMeasured(measured, QString::fromStdString(code));
        };

        later(turn, std::move(when));
    };

    events.inspected = [this, turn](const files::Messages::Inspected& what, const std::string& code)
    {
        auto when = [this, what, code]
        {
            m_inspector.inspected(what, QString::fromStdString(code));
        };

        later(turn, std::move(when));
    };

    events.part = [this, turn](const files::Messages::Part& part, const std::string& code)
    {
        auto when = [this, part, code]
        {
            m_inspector.part(part, QString::fromStdString(code));
        };

        later(turn, std::move(when));
    };

    events.found = [this, turn](const files::Messages::Found& found)
    {
        auto when = [this, found]
        {
            if (found.id == m_finding)
            {
                m_folder.addFound(found.count, found.looked);
            }
        };

        later(turn, std::move(when));
    };

    events.searched = [this, turn](std::uint32_t id, const std::string& code)
    {
        auto when = [this, id, code]
        {
            if (id == m_finding)
            {
                m_finding = 0;
                m_folder.endSearch(code == "more" ? tr("There are more. Search for a longer part of the name.")
                                                  : DiskWords::reason(QString::fromStdString(code)));
            }
        };

        later(turn, std::move(when));
    };

    events.done = [this, turn](std::uint32_t id, const std::string& code)
    {
        auto when = [this, id, code]
        {
            onDone(id, QString::fromStdString(code));
        };

        later(turn, std::move(when));
    };

    events.rows = [this, turn](const std::vector<Listed>& rows, bool all)
    {
        auto when = [this, rows, all]
        {
            onRows(rows, all);
        };

        later(turn, std::move(when));
    };

    events.ended = [this, turn](const std::string& reason)
    {
        auto when = [this, reason]
        {
            onEnded(QString::fromStdString(reason));
        };

        later(turn, std::move(when));
    };

    return events;
}

void DiskDesk::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& g,
                         sealed::Handshake::KeyPair keys, const std::string& knownKey)
{
    Viewer::Options options;
    options.session = g.session;
    options.machineId = m_machine.toStdString();
    options.keys = std::move(keys);
    options.expectedKey = knownKey;

    m_session = std::make_unique<Viewer>(std::move(link), std::move(options), m_transfers, events());
    m_session->start();
    say(tr("Waiting for %1. %2").arg(m_name, whenTold()), 1);
    setHint(waitingHint());
}

void DiskDesk::requested()
{
    if (!verifying() && !m_live)
    {
        say(tr("%1 has the request and is connecting.").arg(m_name), 1);
    }
}

void DiskDesk::accepted()
{
    say(tr("Connecting to %1.").arg(m_name), 1);
    m_session->confirm();
}

void DiskDesk::onWelcome(const files::Messages::Welcome& w)
{
    m_poll.stop();
    m_ends = QDateTime::currentMSecsSinceEpoch() + std::int64_t(w.seconds) * 1000;
    m_welcome = w;
    m_live = true;
    m_queue.setMayAlter(w.change);
    go({});
    m_tick.start();
    say({}, 1);
    showHint();
    showStats();
    emit changed();
}

std::uint32_t DiskDesk::page(const files::Messages::Page& question)
{
    return m_session ? m_session->page(question) : 0;
}

void DiskDesk::askRoots()
{
    files::Messages::Page question;

    question.count = files::Messages::kRows;
    question.fresh = true;

    m_askedRoots = page(question);
}

void DiskDesk::onPaged(const files::Messages::Paged& page, const QString& code)
{
    if (page.id != m_askedRoots)
    {
        if (!m_folder.take(page, DiskWords::reason(code)))
        {
            m_tree.take(page);
        }

        return;
    }

    m_askedRoots = 0;
    m_roots = page.items;
    m_tree.setRoots(m_roots);

    // one disk, or one folder: there is nothing to choose between
    if (m_folder.path().isEmpty() && m_roots.size() == 1)
    {
        open(m_roots[0].name);
    }

    emit changed();
}

void DiskDesk::there(const std::vector<std::string>& paths, std::function<void(const std::vector<std::string>&)> then)
{
    std::vector<std::string> some;

    std::ranges::copy_if(paths, std::back_inserter(some), Names::absolute); // what can't be a path isn't there

    if (some.empty() || some.size() > Operation::kPaths)
    {
        return then({});
    }

    if (const std::uint32_t id = m_session ? m_session->there(some) : 0)
    {
        m_there[id] = std::move(then);
    }
}

void DiskDesk::onPresent(const files::Messages::Present& present)
{
    if (const auto asked = m_there.extract(present.id))
    {
        asked.mapped()(present.paths);
    }
}

// Only what is over in the folder that is shown changes what it shows.
void DiskDesk::onRows(const std::vector<Listed>& rows, bool all)
{
    const std::string here = m_folder.path().toStdString();
    for (const Listed& one : m_queue.told(rows, all))
    {
        const bool from = one.kind != Kind::Send && Names::folderOf(one.path) == here;
        const bool to = one.to == here;
        if (one.kind != Kind::Get && (from || to))
        {
            m_again.start();
        }
    }
}

void DiskDesk::onDone(std::uint32_t, const QString& code)
{
    if (!code.isEmpty())
    {
        say(DiskWords::reason(code), 5);
    }
}

void DiskDesk::say(const QString& text, int tone)
{
    m_said = text;
    m_saidTone = tone;
    emit changed();
}

void DiskDesk::showStats()
{
    if (m_live)
    {
        m_stats = timeLeft(m_ends, m_session->roundTripMs());
        emit statsChanged();
    }
}

QVariantList DiskDesk::places() const
{
    QVariantList out;

    if (!m_live || m_welcome.limited)
    {
        return out;
    }

    for (const std::string& place : files::Places::all())
    {
        if (const std::string path = files::Places::path(place, m_welcome.system); !path.empty())
        {
            out << QVariantMap
            {
                {
                    "text",
                    DiskWords::place(place)
                },
                {
                    "path",
                    QString::fromStdString(path)
                }
            };
        }
    }

    return out;
}

QVariantList DiskDesk::crumbs() const
{
    QVariantList out;

    std::string path = m_folder.path().toStdString();
    while (!path.empty())
    {
        const std::string name = Names::last(path);

        out.prepend(QVariantMap
        {
            { "text", name.empty() ? QString::fromStdString(path) : DiskWords::shown(name) },
            { "path", QString::fromStdString(path) }
        });
        path = Names::folderOf(path);
    }

    return out;
}

void DiskDesk::go(const QString& path)
{
    if (!m_live)
    {
        return;
    }

    if (path.isEmpty())
    {
        m_folder.load({});

        return askRoots(); // another disk may be there since
    }

    open(path.toStdString());
}

void DiskDesk::open(const std::string& path, const QString& near)
{
    endSearch();
    m_folder.load(path, near);

    if (!path.empty())
    {
        m_tree.reveal(path);
    }

    std::vector<std::string> held = m_folder.held();

    held.resize(std::min(held.size(), Operation::kPaths));

    // what was chosen since then wasn't asked about
    const auto forget = [this, path, held](const std::vector<std::string>& is)
    {
        QSet<QString> gone;

        for (const std::string& one : held)
        {
            if (std::ranges::find(is, one) == is.end())
            {
                gone.insert(QString::fromStdString(one));
            }
        }

        if (!gone.isEmpty() && m_folder.path().toStdString() == path)
        {
            m_folder.forget(gone);
        }
    };

    there(held, forget);
}

void DiskDesk::refresh()
{
    if (m_folder.results())
    {
        return search(m_folder.search());
    }

    go(m_folder.path());
}

void DiskDesk::search(const QString& text)
{
    const QString want = text.trimmed().left(int(files::Look::kText) / 4); // as UTF-8 it fits, too

    if (!m_live || want.isEmpty() || m_folder.path().isEmpty())
    {
        return;
    }

    m_folder.beginSearch(want);
    m_finding = m_session->find(m_folder.path().toStdString(), want.toStdString());
}

void DiskDesk::endSearch()
{
    if (m_finding)
    {
        m_finding = 0;
        m_session->find(m_folder.path().toStdString(), {});
        m_folder.endSearch({});
    }
}

void DiskDesk::openRow(const QString& key)
{
    const Entry* one = m_folder.find(key);
    if (one && one->usable && (one->kind == Entry::Kind::Folder || one->kind == Entry::Kind::Volume))
    {
        go(QString::fromStdString(m_folder.pathOf(*one)));
    }
    else if (one && m_folder.results())
    {
        const std::string path = m_folder.pathOf(*one); // where it was found

        open(Names::folderOf(path), QString::fromStdString(Names::last(path)));
    }
}

// Above the folders its owner allows there is nothing to see but these.
void DiskDesk::up()
{
    const auto isRoot = [here = m_folder.path().toStdString()](const Entry& e)
    {
        return e.name == here;
    };

    const bool top = std::ranges::any_of(m_roots, isRoot);

    go(top ? QString() : QString::fromStdString(Names::folderOf(m_folder.path().toStdString())));
}

// While a folder is read again, what was looked at stays.
void DiskDesk::look()
{
    if (m_folder.state() == DiskFolder::Loading)
    {
        return;
    }

    const Entry* one = m_folder.find(m_folder.chosen());
    if (one && one->usable)
    {
        m_inspector.show(m_folder.pathOf(*one), *one);
    }
    else if (!m_inspector.name().isEmpty())
    {
        m_inspector.clear();
    }
}

void DiskDesk::setChoose(Choose choose)
{
    m_orders->setChoose({ std::move(choose.files), std::move(choose.folder) });
}

QString DiskDesk::whyNotGet() const
{
    return m_may->whyNotGet();
}

QString DiskDesk::whyNotDownload() const
{
    return m_may->whyNotDownload();
}

QString DiskDesk::whyNotChange() const
{
    return m_may->whyNotChange();
}

QString DiskDesk::whyNotPut() const
{
    return m_may->whyNotPut();
}

QString DiskDesk::whyNotTake() const
{
    return m_may->whyNotTake();
}

QString DiskDesk::whyNotRename() const
{
    return m_may->whyNotRename();
}

QString DiskDesk::whyNotCopyHere() const
{
    return m_may->whyNotCopyHere(m_orders->carries());
}

QString DiskDesk::carried() const
{
    return m_orders->carried();
}

void DiskDesk::carry()
{
    m_orders->carry();
}

void DiskDesk::dropCarried()
{
    m_orders->dropCarried();
}

void DiskDesk::putHere(bool move)
{
    m_orders->putHere(move);
}

void DiskDesk::sendFiles()
{
    m_orders->sendFiles();
}

void DiskDesk::sendFolder()
{
    m_orders->sendFolder();
}

void DiskDesk::sendUrls(const QList<QUrl>& urls)
{
    m_orders->sendUrls(urls);
}

void DiskDesk::askDelete()
{
    m_orders->askDelete();
}

void DiskDesk::add(const Operation& op, const std::vector<std::string>& mine)
{
    if (!m_live)
    {
        return;
    }

    if (const std::string why = op.problem(); !why.empty())
    {
        return say(DiskWords::reason(QString::fromStdString(why)), 5);
    }

    say({}, 1);
    m_session->add(op, mine);
}

void DiskDesk::get()
{
    if (!whyNotGet().isEmpty())
    {
        return;
    }

    m_orders->getAll(m_folder.pickedPaths());
}

void DiskDesk::download()
{
    if (whyNotDownload().isEmpty())
    {
        m_orders->getAll({ m_inspector.path().toStdString() });
    }
}

void DiskDesk::askNewFolder()
{
    if (whyNotPut().isEmpty())
    {
        m_naming.ask({}, m_welcome.system);
    }
}

void DiskDesk::askRename()
{
    if (whyNotRename().isEmpty())
    {
        m_naming.ask(m_folder.pickedPaths().front(), m_welcome.system);
    }
}

void DiskDesk::alter(const QString& operation, Change change)
{
    if (const Listed* one = m_queue.find(operation); one && m_live)
    {
        m_session->alter(one->number, change);
    }
}

void DiskDesk::pause(const QString& operation)
{
    alter(operation, Change::Pause);
}

void DiskDesk::resume(const QString& operation)
{
    alter(operation, Change::Resume);
}

void DiskDesk::remove(const QString& operation)
{
    alter(operation, Change::Remove);
}

// Its folder with it marked. It came from another computer, so it is never opened from here.
void DiskDesk::showPlace(const QString& operation)
{
    const Listed* one = m_queue.find(operation);
    const std::vector<std::string> places = one ? m_transfers.places(one->number) : std::vector<std::string>();

    if (places.empty())
    {
        return;
    }

    const QString path = QString::fromStdString(places[0]);

#if defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), { QStringLiteral("-R"), path });
#elif defined(Q_OS_WIN)
    QProcess explorer;

    explorer.setProgram(QStringLiteral("explorer.exe"));
    explorer.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(path)));
    explorer.startDetached();
#else
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
}

void DiskDesk::drop()
{
    m_live = false;
    m_tick.stop();
    m_again.stop();
    m_session.reset();
    m_stats.clear();
    m_said.clear();
    m_roots.clear();
    m_orders->clear();
    m_finding = 0;
    m_askedRoots = 0;
    m_folder.clear();
    m_queue.clear();
    m_tree.clear();
    m_there.clear();
    m_inspector.clear();
    emit statsChanged();
    emit changed();
}

QString DiskDesk::howToCompare(const QString&, const QString& print) const
{
    return tr("Run “updraftd fingerprint --config FILE” on the machine itself: it must print %1.\n"
              "Don't rely on the fleet server or anyone on this connection.")
        .arg(print);
}

QString DiskDesk::liveHint(bool) const
{
    return m_welcome.change ? tr("What you do here is in the machine's history. Whoever sits there can stop it.")
                            : tr("Only to look and get: nothing there can be changed.");
}

QString DiskDesk::lost() const
{
    const int mine = m_queue.travelling();

    return mine
               ? tr("Transfers that wait up to 24 hours for you to come back: %1. To give one up, remove it first. Everything else goes on.")
                     .arg(mine)
               : tr("What the machine was asked to do goes on without this window.");
}

QString DiskDesk::reason(const QString& code) const
{
    if (code == u"busy")
    {
        return tr("Someone already has them open on this machine.");
    }

    if (code == u"unsupported")
    {
        return tr("This machine's agent can't show them.");
    }

    const QString words = DiskWords::reason(code);

    return code.isEmpty() ? tr("The session ended.") : words == code ? ManageDesk::reasonText(code) : words;
}

} // namespace updraft::fleet_ui
