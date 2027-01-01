#include "updraft/session_ui/DiskDesk.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/files/Names.h"
#include "updraft/files/Places.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/session_ui/ManageDesk.h"
#include "updraft/ui_style/Icons.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QProcess>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;
using files::Listed;
using files::Names;
using files::Operation;
using Kind = Operation::Kind;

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
      m_naming(m_folder,
               [this](const Operation& op)
               {
                   add(op);
               })
{
    m_choose.files = []
    {
        return QFileDialog::getOpenFileNames(nullptr, tr("Files to send"));
    };

    m_choose.folder = [](const QString& title)
    {
        return QFileDialog::getExistingDirectory(nullptr, title);
    };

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

    events.entries = [this, turn](std::uint32_t id, std::vector<Entry> all, const std::string& code)
    {
        auto when = [this, id, all = std::move(all), code]
        {
            onEntries(id, all, QString::fromStdString(code));
        };

        later(turn, std::move(when));
    };

    events.measured = [this, turn](const files::Messages::Measured& measured, const std::string& code)
    {
        auto when = [this, measured, code]
        {
            onMeasured(measured, QString::fromStdString(code));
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
    m_askedRoots = m_session->list({});
    m_tick.start();
    say({}, 1);
    showHint();
    showStats();
    emit changed();
}

void DiskDesk::onEntries(std::uint32_t id, std::vector<Entry> all, const QString& code)
{
    const bool more = code == u"more";

    if (id == m_askedRoots)
    {
        m_askedRoots = 0;
        m_roots = all;

        // one disk, or one folder: there is nothing to choose between
        if (m_folder.path().isEmpty() && m_roots.size() == 1)
        {
            go(QString::fromStdString(m_roots[0].name));
        }
        else if (m_folder.path().isEmpty())
        {
            m_folder.put(std::move(all), DiskWords::reason(code), code.isEmpty() || more);
        }

        emit changed();
        return;
    }

    if (id != m_asked)
    {
        return; // of a folder that was left since
    }

    m_asked = 0;
    m_folder.put(std::move(all), DiskWords::reason(code), code.isEmpty() || more);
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
    std::vector<std::string> shown;

    const auto add = [&](const QString& text, const std::string& path, ui_style::Glyph glyph)
    {
        if (std::ranges::find(shown, path) != shown.end())
        {
            return;
        }

        shown.push_back(path);

        out << QVariantMap
        {
            {
                "text",
                text
            },
            {
                "path",
                QString::fromStdString(path)
            },
            {
                "glyph",
                int(glyph)
            }
        };
    };

    for (const Entry& e : m_roots)
    {
        const bool disk = e.kind == Entry::Kind::Volume;
        const std::string name = Names::last(e.name);

        add(e.name == "/" ? tr("The disk") : DiskWords::shown(name.empty() ? e.name : name), e.name,
            disk ? ui_style::Glyph::Computer : ui_style::Glyph::Folder);
    }

    if (m_live && !m_welcome.limited)
    {
        for (const std::string& place : files::Places::all())
        {
            if (const std::string path = files::Places::path(place, m_welcome.system); !path.empty())
            {
                add(DiskWords::place(place), path, ui_style::Glyph::Folder);
            }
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

    m_folder.load(path.toStdString());

    if (path.isEmpty())
    {
        m_askedRoots = m_session->list({});
        return;
    }

    m_asked = m_session->list(path.toStdString());
}

void DiskDesk::refresh()
{
    go(m_folder.path());
}

void DiskDesk::openRow(const QString& key)
{
    const Entry* one = m_folder.find(key);
    if (one && one->usable && (one->kind == Entry::Kind::Folder || one->kind == Entry::Kind::Volume))
    {
        go(QString::fromStdString(m_folder.pathOf(*one)));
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

std::vector<std::string> DiskDesk::pickedPaths() const
{
    std::vector<std::string> out;

    for (const Entry& e : m_folder.picked())
    {
        out.push_back(m_folder.pathOf(e));
    }

    return out;
}

QString DiskDesk::whyNotGet() const
{
    const std::vector<Entry> some = m_folder.picked();

    const auto can = [](const Entry& e)
    {
        return e.usable && (e.kind == Entry::Kind::File || e.kind == Entry::Kind::Folder);
    };

    return !m_live                           ? tr("Nothing is connected.")
           : some.empty()                    ? tr("Choose files or folders first.")
           : some.size() > Operation::kPaths ? DiskWords::reason("too-many")
           : std::ranges::all_of(some, can)  ? QString()
                                             : tr("Only files and folders can be got.");
}

QString DiskDesk::whyNotChange() const
{
    return !m_live            ? tr("Nothing is connected.")
           : m_welcome.change ? QString()
                              : tr("This session is only to look and get.");
}

QString DiskDesk::whyNotPut() const
{
    const QString why = whyNotChange();

    return why.isEmpty() && m_folder.path().isEmpty() ? tr("Open a folder first.") : why;
}

QString DiskDesk::whyNotTake() const
{
    const std::vector<Entry> some = m_folder.picked();

    const auto isFixed = [](const Entry& e)
    {
        return !e.usable || e.kind == Entry::Kind::Volume;
    };

    const QString why = whyNotPut();

    return !why.isEmpty()                       ? why
           : some.empty()                       ? tr("Choose files or folders first.")
           : some.size() > Operation::kPaths    ? DiskWords::reason("too-many")
           : std::ranges::any_of(some, isFixed) ? tr("One of these has a name that can't be written here.")
                                                : QString();
}

QString DiskDesk::whyNotRename() const
{
    const QString why = whyNotTake();

    return why.isEmpty() && m_folder.picked().size() != 1 ? tr("One at a time.") : why;
}

QString DiskDesk::carried() const
{
    if (m_carried.empty())
    {
        return {};
    }

    const QString first = DiskWords::shown(Names::last(m_carried[0]));
    const QString from = DiskWords::shown(Names::folderOf(m_carried[0]));

    return m_carried.size() == 1 ? tr("%1 from %2. Open the folder it should go to.").arg(first, from)
                                 : tr("%1 and %2 more from %3. Open the folder they should go to.")
                                       .arg(first, QString::number(m_carried.size() - 1), from);
}

QString DiskDesk::whyNotCopyHere() const
{
    const QString why = whyNotPut();

    return why.isEmpty() && !m_carried.empty() && Names::folderOf(m_carried[0]) == m_folder.path().toStdString()
               ? tr("They are in this folder already.")
               : why;
}

void DiskDesk::carry()
{
    if (whyNotTake().isEmpty())
    {
        m_carried = pickedPaths();
        emit changed();
    }
}

void DiskDesk::dropCarried()
{
    m_carried.clear();
    emit changed();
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

void DiskDesk::askToReplace(const QStringList& there, const QString& where, const std::function<void(bool replace)>& go)
{
    if (there.isEmpty())
    {
        return go(false);
    }

    const QString what =
        there.size() == 1 ? there[0] : tr("%1 and %2 more").arg(there[0], QString::number(there.size() - 1));

    auto answer = [go]
    {
        go(true);
    };

    sure()->ask(
    {
        tr("Replace %1?").arg(what), tr("%1 has that already. What is there now is lost.").arg(where), tr("Replace")
    },
                std::move(answer));
}

void DiskDesk::unlessThere(const std::vector<std::string>& names, const std::function<void(bool replace)>& go)
{
    QStringList there;

    for (const std::string& name : names)
    {
        if (m_folder.has(name))
        {
            there << DiskWords::shown(name);
        }
    }

    askToReplace(there, tr("This folder"), go);
}

void DiskDesk::putHere(bool move)
{
    if (!whyNotCopyHere().isEmpty() || m_carried.empty())
    {
        return;
    }

    std::vector<std::string> names;

    for (const std::string& path : m_carried)
    {
        names.push_back(Names::last(path));
    }

    const auto go = [this, move, to = m_folder.path().toStdString()](bool replace)
    {
        Operation op;
        op.kind = move ? Kind::Move : Kind::Copy;
        op.paths = std::exchange(m_carried, {});
        op.to = to;
        op.replace = replace;

        add(op);
        emit changed();
    };

    unlessThere(names, go);
}

void DiskDesk::get()
{
    if (!whyNotGet().isEmpty())
    {
        return;
    }

    const std::vector<std::string> paths = pickedPaths();
    const QString folder = m_choose.folder(tr("Where the files go"));

    if (folder.isEmpty())
    {
        return;
    }

    QStringList there;

    for (const std::string& path : paths)
    {
        const QString name = QString::fromStdString(Names::tame(Names::last(path)));
        if (QFileInfo::exists(folder + u'/' + name))
        {
            there << name;
        }
    }

    const auto go = [this, paths, folder](bool replace)
    {
        Operation op;
        op.kind = Kind::Get;
        op.paths = paths;
        op.replace = replace;

        add(op, { QDir::fromNativeSeparators(folder).toStdString() });
    };

    askToReplace(there, tr("That folder"), go);
}

void DiskDesk::sendFiles()
{
    if (whyNotPut().isEmpty())
    {
        send(m_choose.files());
    }
}

void DiskDesk::sendFolder()
{
    if (!whyNotPut().isEmpty())
    {
        return;
    }

    if (const QString folder = m_choose.folder(tr("The folder to send")); !folder.isEmpty())
    {
        send({ folder });
    }
}

void DiskDesk::sendUrls(const QList<QUrl>& urls)
{
    if (const QString why = whyNotPut(); !why.isEmpty())
    {
        return say(why, 5);
    }

    QStringList files;

    for (const QUrl& url : urls)
    {
        if (url.isLocalFile())
        {
            files << url.toLocalFile();
        }
    }

    send(files);
}

void DiskDesk::send(const QStringList& files)
{
    if (files.isEmpty())
    {
        return;
    }

    Operation op;
    op.kind = Kind::Send;
    op.to = m_folder.path().toStdString();

    std::vector<std::string> mine;
    bool whole = true; // without folders it is known how much it is

    for (const QString& file : files)
    {
        const QFileInfo info(QDir::cleanPath(QDir::fromNativeSeparators(file)));

        op.paths.push_back(info.fileName().normalized(QString::NormalizationForm_C).toStdString());
        mine.push_back(info.absoluteFilePath().toStdString());
        op.bytes += info.isFile() ? std::uint64_t(info.size()) : 0;
        whole = whole && info.isFile();
    }

    op.bytes = whole ? op.bytes : 0;

    const auto go = [this, op, mine](bool replace)
    {
        Operation mineToo = op;
        mineToo.replace = replace;

        add(mineToo, mine);
    };

    unlessThere(op.paths, go);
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
        m_naming.ask(pickedPaths().front(), m_welcome.system);
    }
}

// How much it is, is counted first: that is what the question is about.
void DiskDesk::askDelete()
{
    if (!whyNotTake().isEmpty() || m_measuring)
    {
        return;
    }

    m_deleting = pickedPaths();
    m_measuring = m_session->measure(m_deleting);
    say(tr("Counting what would be deleted…"), 2);
}

void DiskDesk::onMeasured(const files::Messages::Measured& measured, const QString& code)
{
    if (measured.id != m_measuring)
    {
        return;
    }

    m_measuring = 0;
    say({}, 1);

    if (!code.isEmpty() && code != u"more")
    {
        return say(DiskWords::reason(code), 5);
    }

    const QString amount = DiskWords::amount(measured.items, measured.bytes);
    const QString first = DiskWords::shown(Names::last(m_deleting[0]));
    const QString what =
        m_deleting.size() == 1 ? first : tr("%1 and %2 more").arg(first, QString::number(m_deleting.size() - 1));

    const auto go = [this, paths = std::exchange(m_deleting, {})]
    {
        Operation op;
        op.kind = Kind::Delete;
        op.paths = paths;

        add(op);
    };

    sure()->ask(
    {
        tr("Delete %1 on %2?").arg(what, m_name),
        (code.isEmpty() ? tr("%1. There is no trash: they are gone for good.")
                        : tr("More than %1. There is no trash: they are gone for good."))
            .arg(amount),
        tr("Delete")
    },
                go);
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
    m_carried.clear();
    m_deleting.clear();
    m_asked = m_askedRoots = m_measuring = 0;
    m_folder.clear();
    m_queue.clear();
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
