#include "updraft/fleet_forms/FetchForm.h"

#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"

#include <QLocale>

namespace updraft::fleet_ui
{

FetchForm::FetchForm(QObject* parent)
    : SendForm(parent)
{
    connect(&m_copy, &LocalCopy::progressed, this, &FetchForm::progressChanged);

    const auto onChanged = [this]
    {
        if (m_copy.stopped())
        {
            m_note.clear();
        }

        emit changed();
    };

    connect(&m_copy, &LocalCopy::changed, this, onChanged);
}

void FetchForm::begin()
{
    m_copy.stop();

    for (QString* f : { &m_address, &m_name, &m_sha, &m_size, &m_note })
    {
        f->clear();
    }

    emit changed();
}

void FetchForm::set(QString* field, const QString& value)
{
    if (*field == value)
    {
        return;
    }

    *field = value;

    m_note.clear();
    emit changed();
}

QString FetchForm::given() const
{
    const auto url = base::Url::parse(m_address.toStdString());
    const std::string path = url ? url->path() : std::string();

    return QString::fromStdString(base::Url::percentDecode(path.substr(path.find_last_of('/') + 1)));
}

fleet::Fetch FetchForm::fetch() const
{
    fleet::Fetch fetch;
    fetch.url = m_address.toStdString();
    fetch.name = (m_name.isEmpty() ? given() : m_name).toStdString();
    fetch.sha256 = m_sha.toStdString();
    fetch.size = m_size.toLongLong();

    return fetch;
}

QString FetchForm::addressProblem() const
{
    return m_address.isEmpty() || fleet::Fetch::validUrl(m_address.toStdString())
               ? QString()
               : tr("An https address, without a user name or password.");
}

QString FetchForm::nameProblem() const
{
    if (m_name.isEmpty() && (m_address.isEmpty() || !addressProblem().isEmpty()))
    {
        return {};
    }

    if (m_name.isEmpty() && given().isEmpty())
    {
        return tr("The address names no file: give it a name.");
    }

    return fleet::Fetch::validName(fetch().name)
               ? QString()
               : tr("Letters, digits, “.”, “_”, “+” or “-”, not starting with a dot.");
}

QString FetchForm::shaProblem() const
{
    return LocalCopy::shaProblem(m_sha);
}

QString FetchForm::sizeProblem() const
{
    bool number = false;
    const qint64 size = m_size.toLongLong(&number);

    return m_size.isEmpty() || (number && size > 0 && size <= fleet::Fetch::kMaxSize) ? QString()
                                                                                      : tr("In bytes, 64 GiB at most.");
}

QString FetchForm::problem() const
{
    if (reading())
    {
        return tr("Reading the local copy.");
    }

    for (const QString& why : { addressProblem(), nameProblem(), shaProblem(), sizeProblem() })
    {
        if (!why.isEmpty())
        {
            return why;
        }
    }

    if (m_address.isEmpty())
    {
        return tr("Give the address.");
    }

    return m_sha.isEmpty() || m_size.isEmpty() ? tr("Give the SHA-256 and the size.") : QString();
}

QString FetchForm::sentence() const
{
    const auto url = base::Url::parse(m_address.toStdString());

    return tr("Download %1 (%2) from %3")
        .arg(QString::fromStdString(fetch().name),
             QLocale().formattedDataSize(fetch().size, 1, QLocale::DataSizeTraditionalFormat),
             QString::fromStdString(url ? url->host() : std::string()));
}

QString FetchForm::takenBy() const
{
    return tr(
        "Goes into each machine's downloads folder. Only machines whose owner turned downloads on and listed that host take it. The file is checked against its SHA-256; progress comes back here.");
}

BuiltCommand FetchForm::build(const Order& o) const
{
    return PushPlanner::buildFetch(fetch(), o.target, o.now, o.lastSerial, o.minutes);
}

void FetchForm::chooseCopy()
{
    if (const QString path = m_copy.pick(); !path.isEmpty())
    {
        readCopy(path);
    }
}

void FetchForm::took(const LocalCopy::Identity& i)
{
    m_note = i.ok ? tr("Taken from the local copy.") : LocalCopy::unreadable();

    if (!i.ok)
    {
        return;
    }

    m_sha = i.sha;
    m_size = QString::number(i.size);
}

void FetchForm::readCopy(const QString& path)
{
    const auto out = [this](const LocalCopy::Identity& i)
    {
        took(i);
    };

    m_copy.read(path, out);
}

} // namespace updraft::fleet_ui
