#include "DiskOrders.h"

#include "updraft/files/Names.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/session_ui/SureDesk.h"

#include <QDir>
#include <QFileInfo>

#include <utility>

namespace updraft::fleet_ui
{

using files::Names;
using files::Operation;
using Kind = Operation::Kind;

QString DiskOrders::carried() const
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

void DiskOrders::carry()
{
    if (m_may.whyNotTake().isEmpty())
    {
        m_carried = m_host.folder().pickedPaths();
        m_host.changed();
    }
}

void DiskOrders::clear()
{
    m_carried.clear();
    m_deleting.clear();
    m_measuring = 0;
}

void DiskOrders::dropCarried()
{
    m_carried.clear();
    m_host.changed();
}

void DiskOrders::askToReplace(const QStringList& there, const QString& where,
                              const std::function<void(bool replace)>& go)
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

    m_host.question().ask(
    {
        tr("Replace %1?").arg(what), tr("%1 has that already. What is there now is lost.").arg(where), tr("Replace")
    },
                          std::move(answer));
}

void DiskOrders::unlessThere(const std::vector<std::string>& names, const std::function<void(bool replace)>& go)
{
    std::vector<std::string> paths;

    for (const std::string& name : names)
    {
        paths.push_back(Names::join(m_host.folder().path().toStdString(), name));
    }

    const auto then = [this, go](const std::vector<std::string>& is)
    {
        QStringList there;

        for (const std::string& path : is)
        {
            there << DiskWords::shown(Names::last(path));
        }

        askToReplace(there, tr("This folder"), go);
    };

    m_host.there(paths, then);
}

void DiskOrders::putHere(bool move)
{
    if (!m_may.whyNotCopyHere(m_carried).isEmpty() || m_carried.empty())
    {
        return;
    }

    std::vector<std::string> names;

    for (const std::string& path : m_carried)
    {
        names.push_back(Names::last(path));
    }

    const auto go = [this, move, to = m_host.folder().path().toStdString()](bool replace)
    {
        Operation op;
        op.kind = move ? Kind::Move : Kind::Copy;
        op.paths = std::exchange(m_carried, {});
        op.to = to;
        op.replace = replace;

        m_host.add(op, {});
        m_host.changed();
    };

    unlessThere(names, go);
}

void DiskOrders::getAll(const std::vector<std::string>& paths)
{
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
        op.replace = replace;

        const std::string to = QDir::fromNativeSeparators(folder).toStdString();

        for (const std::string& path : paths.size() <= kApart ? paths : std::vector<std::string>())
        {
            op.paths = { path };
            m_host.add(op, { to });
        }

        if (paths.size() > kApart)
        {
            op.paths = paths;
            m_host.add(op, { to });
        }
    };

    askToReplace(there, tr("That folder"), go);
}

void DiskOrders::sendFiles()
{
    if (m_may.whyNotPut().isEmpty())
    {
        send(m_choose.files());
    }
}

void DiskOrders::sendFolder()
{
    if (!m_may.whyNotPut().isEmpty())
    {
        return;
    }

    if (const QString folder = m_choose.folder(tr("The folder to send")); !folder.isEmpty())
    {
        send({ folder });
    }
}

void DiskOrders::sendUrls(const QList<QUrl>& urls)
{
    if (const QString why = m_may.whyNotPut(); !why.isEmpty())
    {
        return m_host.say(why, 5);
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

void DiskOrders::send(const QStringList& files)
{
    if (files.isEmpty())
    {
        return;
    }

    std::vector<Operation> ops;
    std::vector<std::vector<std::string>> mine;
    std::vector<std::string> names;

    bool whole = true; // without folders it is known how much it is
    for (const QString& file : files)
    {
        const QFileInfo info(QDir::cleanPath(QDir::fromNativeSeparators(file)));

        if (ops.empty() || std::size_t(files.size()) <= kApart)
        {
            ops.emplace_back();
            ops.back().kind = Kind::Send;
            ops.back().to = m_host.folder().path().toStdString();
            mine.emplace_back();
            whole = true;
        }

        Operation& op = ops.back();

        names.push_back(info.fileName().normalized(QString::NormalizationForm_C).toStdString());
        op.paths.push_back(names.back());
        mine.back().push_back(info.absoluteFilePath().toStdString());
        whole = whole && info.isFile();
        op.bytes = whole ? op.bytes + std::uint64_t(info.size()) : 0;
    }

    const auto go = [this, ops, mine](bool replace)
    {
        for (std::size_t i = 0; i < ops.size(); ++i)
        {
            Operation op = ops[i];

            op.replace = replace;

            m_host.add(op, mine[i]);
        }
    };

    unlessThere(names, go);
}

// How much it is, is counted first: that is what the question is about.
void DiskOrders::askDelete()
{
    if (!m_may.whyNotTake().isEmpty() || m_measuring)
    {
        return;
    }

    m_deleting = m_host.folder().pickedPaths();
    m_measuring = m_host.measure(m_deleting);
    m_host.say(tr("Counting what would be deleted…"), 2);
}

void DiskOrders::onMeasured(const files::Messages::Measured& measured, const QString& code)
{
    if (measured.id != m_measuring)
    {
        return;
    }

    m_measuring = 0;
    m_host.say({}, 1);

    if (!code.isEmpty() && code != u"more")
    {
        return m_host.say(DiskWords::reason(code), 5);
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

        m_host.add(op, {});
    };

    m_host.question().ask(
    {
        tr("Delete %1 on %2?").arg(what, m_host.machineName()),
        (code.isEmpty() ? tr("%1. There is no trash: they are gone for good.")
                        : tr("More than %1. There is no trash: they are gone for good."))
            .arg(amount),
        tr("Delete")
    },
                          go);
}

} // namespace updraft::fleet_ui
