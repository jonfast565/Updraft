#include "updraft/setup_ui/SetupWizard.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QHash>

namespace updraft::setup_ui
{

namespace
{

// The publisher's pictures come with the package.
class Picture
{
public:
    static QImage of(const setup::SetupSession& s, const std::string& name)
    {
        const std::string file = s.payloadFile(name);
        return file.empty() ? QImage() : QImage(SetupWords::q(file));
    }
};

} // namespace

SetupWizard::SetupWizard(setup::SetupSession& session, Mode mode, QObject* parent)
    : QObject(parent),
      m_session(session),
      m_says(session, mode),
      m_title(m_says.window()),
      m_icon(Picture::of(session, session.program().wizardIcon)),
      m_art(Picture::of(session, session.program().wizardImage)),
      m_log(session),
      m_run(session, mode, &m_log)
{
    pickFolder = [](const QString& from)
    {
        return QFileDialog::getExistingDirectory(nullptr, QObject::tr("Choose folder"), from);
    };

    openUrl = [](const QUrl& u)
    {
        QDesktopServices::openUrl(u);
    };

    addPages();
    connect(&m_run, &SetupRun::changed, this, &SetupWizard::changed);
    connect(&m_run, &SetupRun::ended, this, &SetupWizard::ended);
    page()->enter();
}

SetupWizard::~SetupWizard() = default;

// The folder, the license and the answers were settled when it was installed, so only an install asks for them.
QStringList SetupWizard::order() const
{
    QStringList o;

    for (const uds::PageIR& p : m_session.program().pages)
    {
        if (const QString type = SetupWords::q(p.type); type == u"custom" || !o.contains(type))
        {
            o << type;
        }
    }

    if (m_says.mode() == Mode::Modify)
    {
        o = QStringList{ "welcome", "components" };
    }
    else if (m_says.mode() != Mode::Install)
    {
        o = QStringList{ "welcome" };
    }
    else if (o.isEmpty())
    {
        o = QStringList{ "welcome", "directory", "components" };
    }

    o.removeAll("finish");

    if (!o.contains("instfiles"))
    {
        o << "instfiles";
    }

    if (o.first() == u"instfiles")
    {
        o.prepend("welcome"); // nothing runs before a button said so
    }

    return o << "finish";
}

void SetupWizard::addPages()
{
    std::vector<uds::PageIR> asked;

    for (const uds::PageIR& p : m_session.program().pages)
    {
        if (p.type == "custom")
        {
            asked.push_back(p);
        }
    }

    std::size_t next = 0;
    const QHash<QString, std::function<SetupPage*()>> makers
    {
        {
            "welcome",
            [this]
            {
                return new WelcomePage(m_session, m_says, this);
            }
        },
        {
            "license",
            [this]
            {
                return new LicensePage(m_session, m_says, this);
            }
        },
        {
            "directory",
            [this]
            {
                return new FolderPage(m_session, m_says, pickFolder,
                                      this);
            }
        },
        {
            "components",
            [this]
            {
                return new SectionsPage(m_session, m_says, this);
            }
        },
        {
            "custom",
            [&]
            {
                return new ScriptPage(m_session, asked.at(next++),
                                      &m_log, pickFolder, this);
            }
        },
        {
            "instfiles",
            [this]
            {
                return new ProgressPage(&m_run, m_says, this);
            }
        },
        {
            "finish",
            [this]
            {
            return new FinishPage(&m_run, m_says, openUrl,
                            this);
            }
        }
    };

    for (const QString& type : order())
    {
        if (makers.contains(type))
        {
            add(makers[type]());
        }
    }
}

void SetupWizard::add(SetupPage* page)
{
    m_pages << page;
    connect(page, &SetupPage::changed, this, &SetupWizard::changed);
    connect(page, &SetupPage::left, this,
            [this, page]
            {
                if (page == this->page())
                {
                    go(m_index + 1);
                }
            });
}

void SetupWizard::setTitle(const QString& title)
{
    m_title = title;
    emit changed();
}

bool SetupWizard::hasArt() const
{
    return !m_art.isNull() && (page()->kind() == SetupPage::Welcome || page()->kind() == SetupPage::Finish);
}

QColor SetupWizard::accent() const
{
    return QColor(SetupWords::q(m_session.program().wizardColor));
}

QString SetupWizard::verb() const
{
    if (page()->kind() == SetupPage::Finish)
    {
        return QObject::tr("Finish");
    }

    return before(SetupPage::Progress) ? m_says.verb() : QObject::tr("Next >");
}

bool SetupWizard::canNext() const
{
    return !page()->busy() && page()->why().isEmpty();
}

// Not back into the run, nor over it.
bool SetupWizard::canBack() const
{
    return m_index > 0 && !page()->busy() && !finished();
}

void SetupWizard::go(int index)
{
    m_index = index;
    page()->enter();
    emit changed();
}

void SetupWizard::next()
{
    if (page()->kind() == SetupPage::Finish)
    {
        return emit closeWanted();
    }

    if (canNext() && page()->leave())
    {
        go(m_index + 1);
    }
}

void SetupWizard::back()
{
    if (canBack())
    {
        go(m_index - 1);
    }
}

void SetupWizard::cancel()
{
    if (!m_run.running())
    {
        return emit closeWanted();
    }

    if (m_run.stopping() || m_asking)
    {
        return;
    }

    m_asking = true;
    emit changed();
}

void SetupWizard::stop()
{
    m_asking = false;
    m_run.stop();
    emit changed();
}

void SetupWizard::goOn()
{
    if (!m_asking)
    {
        return;
    }

    m_asking = false;
    emit changed();
}

bool SetupWizard::mayClose()
{
    if (!m_run.running())
    {
        return true;
    }

    cancel();
    return false;
}

void SetupWizard::ended(bool ok)
{
    m_asking = false;
    go(ok ? m_index + 1 : int(m_pages.size()) - 1); // the last page says what happened
}

} // namespace updraft::setup_ui
