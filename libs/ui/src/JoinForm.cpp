#include "updraft/ui/JoinForm.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "updraft/certs/Certificate.h"
#include "updraft/model/EnrolCode.h"

#include <QFileDialog>
#include <QPointer>

namespace updraft::ui
{

using base::Json;
using certs::Certificate;

namespace
{

constexpr std::size_t kMaxFile = 1024 * 1024;

bool here(const base::Url& u)
{
    return u.scheme() == "http" && (u.host() == "localhost" || u.host() == "127.0.0.1" || u.host() == "::1");
}

}

JoinForm::JoinForm(QObject* parent)
    : QObject(parent)
{
    m_pick = []
    {
        return QFileDialog::getOpenFileName(nullptr, tr("Root certificate or settings file"), {},
                                            tr("Certificates and settings (*.pem *.crt *.json);;All files (*)"));
    };
}

void JoinForm::about(const std::string& program, const std::string& config, bool everybody)
{
    m_program = program;
    m_config = config;
    m_everybody = everybody;
    emit changed();
}

void JoinForm::begin()
{
    m_server.clear();
    m_code.clear();
    m_print.clear();
    m_rootProblem.clear();
    m_refused.clear();
    m_pem.clear();
    m_compared = m_busy = false;
    emit changed();
    emit asked();
}

void JoinForm::put(QString* field, const QString& text)
{
    if (*field == text)
    {
        return;
    }

    *field = text;
    m_refused.clear();
    emit changed();
}

void JoinForm::setServer(const QString& s)
{
    put(&m_server, s);
}

void JoinForm::setCode(const QString& s)
{
    put(&m_code, s);
}

void JoinForm::setCompared(bool on)
{
    if (std::exchange(m_compared, on) != on)
    {
        emit changed();
    }
}

QString JoinForm::serverProblem() const
{
    if (m_server.trimmed().isEmpty())
    {
        return {};
    }

    const auto u = base::Url::parse(m_server.trimmed().toStdString());
    return u && !u->host().empty() && u->userInfo().empty() && (u->scheme() == "https" || here(*u))
               ? QString()
               : tr("An https address, such as https://fleet.example.com.");
}

QString JoinForm::codeProblem() const
{
    std::string why;
    return m_code.trimmed().isEmpty() || EnrolCode::parse(m_code.trimmed().toStdString(), &why)
               ? QString()
               : tr("That is no whole code.");
}

void JoinForm::choose()
{
    const QString file = m_pick();

    if (file.isEmpty())
    {
        return;
    }

    std::string why;
    const auto text = base::Fs::readFile(file.toStdString(), kMaxFile, &why);
    m_refused.clear();
    m_compared = false;
    m_pem.clear();
    m_print.clear();

    if (text)
    {
        take(*text);
    }
    else
    {
        m_rootProblem = QString::fromStdString(why);
    }

    emit changed();
}

void JoinForm::take(const std::string& text)
{
    std::string why;
    const auto file = Json::parse(text);
    const bool settings = file && file->isObject();
    const auto root = settings ? Certificate::parseRootText((*file)["root_certificate"].asString(), &why)
                               : Certificate::parseRoot(text, &why);
    m_rootProblem = root ? QString() : tr("There is no root certificate in that file.");

    if (!root)
    {
        return;
    }

    m_pem = root->pem();
    const QString print = QString::fromStdString(base::Crypto::sha256Hex(root->der()));
    QStringList groups;

    for (int i = 0; i < print.size(); i += 4)
    {
        groups << print.mid(i, 4);
    }

    m_print = groups.join(u' ');

    if (!settings)
    {
        return;
    }

    if (const std::string& url = (*file)["report"]["url"].asString(); !url.empty())
    {
        m_server = QString::fromStdString(url);
    }

    if (const std::string& code = (*file)["enrol_code"].asString(); !code.empty())
    {
        m_code = QString::fromStdString(code);
    }
}

QString JoinForm::whyNot() const
{
    if (m_busy)
    {
        return tr("Joining");
    }

    if (m_program.empty())
    {
        return tr("The updater is not on this computer.");
    }

    if (m_pem.empty())
    {
        return tr("Choose the fleet's root certificate.");
    }

    if (m_server.trimmed().isEmpty())
    {
        return tr("Fill in the server.");
    }

    if (!serverProblem().isEmpty())
    {
        return tr("Check the server's address.");
    }

    if (m_code.trimmed().isEmpty())
    {
        return tr("Fill in the code.");
    }

    if (!codeProblem().isEmpty())
    {
        return tr("Check the code.");
    }

    return m_compared ? QString() : tr("Compare the fingerprint first.");
}

std::string JoinForm::request() const
{
    return Json()
        .set("server", m_server.trimmed().toStdString())
        .set("root", m_pem)
        .set("code", m_code.trimmed().toStdString())
        .dump();
}

void JoinForm::send()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    AgentHelper::Job job
    {
        m_program,
        "enrol",
        "--request",
        { m_everybody ? "--system" : "--user" },
        request(),
        tr("Updraft wants to make this computer a part of a fleet.").toStdString(),
        m_everybody
    };

    if (!m_config.empty())
    {
        job.args.insert(job.args.end(), { "--config", m_config });
    }

    m_busy = true;
    m_refused.clear();
    emit changed();
    AgentHelper::start(m_run, std::move(job),
                       [self = QPointer(this)](const AgentHelper::Result& r)
                       {
                           if (!self)
                           {
                               return;
                           }

                           self->m_busy = false;
                           self->m_refused = r.ok || r.denied ? QString()
                                             : r.output.empty()
                                                 ? tr("It did not work. The agent's own record says why.")
                                                 : QString::fromStdString(r.output);

                           if (r.ok)
                           {
                               self->m_code.clear();
                           }

                           emit self->changed();

                           if (r.ok)
                           {
                               emit self->joined(r.output.empty() ? tr("This computer has joined.")
                                                                  : QString::fromStdString(r.output));
                           }
                       });
}

} // namespace updraft::ui
