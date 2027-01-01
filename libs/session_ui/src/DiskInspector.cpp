#include "updraft/session_ui/DiskInspector.h"

#include "updraft/files/Names.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/session_ui/DiskWords.h"
#include "updraft/ui_style/Icons.h"

#include <QDateTime>
#include <QLocale>
#include <QStringDecoder>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace updraft::fleet_ui
{

using files::Entry;
using files::Names;

DiskInspector::DiskInspector(Ask ask, QObject* parent)
    : QObject(parent),
      m_ask(std::move(ask))
{
    m_soon.setInterval(120);
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, &DiskInspector::ask);
}

int DiskInspector::glyph() const
{
    return int(m_entry.kind == Entry::Kind::File     ? ui_style::Glyph::Script
               : m_entry.kind == Entry::Kind::Volume ? ui_style::Glyph::Computer
                                                     : ui_style::Glyph::Folder);
}

void DiskInspector::setView(View view)
{
    if (std::exchange(m_view, view) != view)
    {
        ask();
        emit changed();
    }
}

void DiskInspector::setAcross(int bytes)
{
    const int good = std::clamp(bytes, 4, 32);
    if (std::exchange(m_across, good) != good)
    {
        emit changed();
    }
}

// The same file again, after its folder was read once more, stays where it was unless it has changed.
void DiskInspector::show(const std::string& path, const Entry& entry)
{
    const bool same =
        path == m_path && entry.size == m_entry.size && entry.changed == m_entry.changed && entry.kind == m_entry.kind;
    if (same)
    {
        return;
    }

    const std::uint64_t at = path == m_path && m_at < entry.size ? m_at : 0;

    clear();
    m_path = path;
    m_entry = entry;
    m_name = DiskWords::shown(Names::last(path).empty() ? path : Names::last(path));
    m_at = at;
    m_soon.start();
    emit changed();
}

void DiskInspector::clear()
{
    m_soon.stop();
    m_path.clear();
    m_name.clear();
    m_entry = {};
    m_facts = {};
    m_inspecting = m_peeking = 0;
    m_known = m_read = false;
    m_whyNot.clear();
    m_whyNotRead.clear();
    m_at = m_size = 0;
    m_bytes.clear();
    emit changed();
}

void DiskInspector::ask()
{
    if (m_path.empty() || m_soon.isActive())
    {
        return;
    }

    if (!m_known && m_inspecting == 0)
    {
        m_inspecting = m_ask.inspect(m_path);
    }

    if (m_view != Details && hasBytes() && !m_read && m_peeking == 0)
    {
        read(m_at);
    }
}

void DiskInspector::read(std::uint64_t at)
{
    m_whyNotRead.clear();
    m_at = at;
    m_read = false;
    m_peeking = m_ask.peek(m_path, at, kPart);
    emit changed();
}

void DiskInspector::again()
{
    const std::string path = m_path;
    const Entry entry = m_entry;

    clear();
    show(path, entry);
}

void DiskInspector::inspected(const files::Messages::Inspected& what, const QString& code)
{
    if (m_inspecting == 0 || what.id != m_inspecting)
    {
        return; // of one that was left since
    }

    m_inspecting = 0;
    m_known = true;
    m_whyNot = DiskWords::reason(code);

    if (code.isEmpty())
    {
        m_entry = what.entry;
        m_facts = what.facts;
    }

    emit changed();
}

void DiskInspector::part(const files::Messages::Part& part, const QString& code)
{
    if (m_peeking == 0 || part.id != m_peeking)
    {
        return;
    }

    m_peeking = 0;
    m_read = true;
    m_whyNotRead = DiskWords::reason(code);
    m_at = part.at;
    m_size = part.size;
    m_bytes = part.bytes;
    emit changed();
}

DiskInspector::State DiskInspector::state() const
{
    if (m_path.empty())
    {
        return Nothing;
    }

    if (m_view == Details)
    {
        return !m_known ? Loading : m_whyNot.isEmpty() ? Filled : Failed;
    }

    if (!hasBytes())
    {
        return Failed;
    }

    if (!m_read)
    {
        return Loading;
    }

    return !m_whyNotRead.isEmpty()             ? Failed
           : m_bytes.empty()                   ? Empty
           : m_view == Text && text().isNull() ? NoText
                                               : Filled;
}

QString DiskInspector::note() const
{
    return m_view == Details ? m_whyNot : hasBytes() ? m_whyNotRead : tr("Only a file has contents to look at.");
}

QVariantList DiskInspector::facts() const
{
    QVariantList out;

    const auto add = [&out](const QString& name, const QString& value)
    {
        if (value.isEmpty())
        {
            return;
        }

        out << QVariantMap
        {
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    };

    const auto time = [](std::int64_t ms)
    {
        return ms ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms), QLocale::ShortFormat) : QString();
    };

    if (!m_known || !m_whyNot.isEmpty())
    {
        return out;
    }

    const QString kind = m_entry.kind == Entry::Kind::File     ? tr("File")
                         : m_entry.kind == Entry::Kind::Folder ? tr("Folder")
                         : m_entry.kind == Entry::Kind::Link   ? tr("Link")
                         : m_entry.kind == Entry::Kind::Volume ? tr("Disk")
                                                               : tr("Device or the like");

    add(tr("Kind"), kind);
    add(tr("Leads to"), DiskWords::shown(m_entry.target));

    if (hasBytes())
    {
        add(tr("Size"), tr("%1 (%2 bytes)")
                            .arg(QtText::bytesIec(double(m_entry.size)), QLocale().toString(qulonglong(m_entry.size))));
    }

    add(tr("Changed"), time(m_entry.changed));
    add(tr("Created"), time(m_facts.made));
    add(tr("Last opened"), time(m_facts.used));
    add(tr("Owner"), DiskWords::shown(m_facts.owner));
    add(tr("Group"), DiskWords::shown(m_facts.group));
    add(tr("Permissions"), DiskWords::shown(m_facts.rights));
    add(tr("Hidden"), m_entry.hidden ? tr("Yes") : QString());

    if (hasBytes() && m_facts.names > 1)
    {
        add(tr("Other names"), tr("%n hard link(s) lead to this file", nullptr, int(m_facts.names)));
    }

    add(tr("Path"), DiskWords::shown(m_path));

    return out;
}

// Null when it is none. UTF-16 is known by its mark, which only its first part has.
QString DiskInspector::text() const
{
    if (!m_read)
    {
        return {};
    }

    std::string_view bytes = m_bytes;
    const bool wide = m_at == 0 && (bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff"));

    if (!wide && bytes.find('\0') != std::string_view::npos)
    {
        return {};
    }

    // it may begin in the middle of a letter
    for (int i = 0; i < 3 && m_at > 0 && !bytes.empty() && (bytes[0] & 0xc0) == 0x80; ++i)
    {
        bytes.remove_prefix(1);
    }

    QStringDecoder decoder(wide ? QStringConverter::Utf16 : QStringConverter::Utf8);
    QString out = decoder(QByteArrayView(bytes.data(), qsizetype(bytes.size())));

    if (decoder.hasError())
    {
        out = QString::fromLatin1(bytes.data(), qsizetype(bytes.size())); // as old programs wrote it
    }

    out.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    out.replace(u'\r', u'\n');

    for (QChar& c : out)
    {
        const bool shown = c == u'\n' || c == u'\t' || (c.isPrint() && c.category() != QChar::Other_Format);

        // what can't be seen, or would turn the order of letters around
        c = shown || c.isSurrogate() || c.isSpace() ? c : QChar(0xfffd);
    }

    return out.isNull() ? QString("") : out;
}

QStringList DiskInspector::lines() const
{
    static constexpr char kDigits[] = "0123456789abcdef";
    QStringList out;

    if (!m_read || m_view != Bytes)
    {
        return out;
    }

    const std::size_t across = std::size_t(m_across);

    out.reserve(qsizetype(m_bytes.size() / across + 1));

    for (std::size_t i = 0; i < m_bytes.size(); i += across)
    {
        QString line = QString::number(m_at + i, 16).rightJustified(8, u'0') + "  ";
        QString letters;

        for (std::size_t k = 0; k < across; ++k)
        {
            const bool there = i + k < m_bytes.size();
            const unsigned char c = there ? static_cast<unsigned char>(m_bytes[i + k]) : 0;

            line += there ? QChar(kDigits[c >> 4]) : QChar(u' ');
            line += there ? QChar(kDigits[c & 15]) : QChar(u' ');
            line += k + 1 == across / 2 && across > 8 ? "  " : " ";
            letters += !there ? QChar(u' ') : c >= 0x20 && c < 0x7f ? QChar(c) : QChar(u'.');
        }

        out << line + ' ' + letters;
    }

    return out;
}

QString DiskInspector::where() const
{
    if (!parts())
    {
        return {};
    }

    const std::uint64_t part = m_at / kPart + 1;
    const std::uint64_t of = (m_size + kPart - 1) / kPart;

    return tr("Part %1 of %2").arg(QLocale().toString(qulonglong(part)), QLocale().toString(qulonglong(of)));
}

void DiskInspector::go(int parts)
{
    const bool can = parts < 0 ? before() : after();
    if (can)
    {
        const std::uint64_t step = std::uint64_t(std::abs(parts)) * kPart;

        read(parts > 0 ? m_at + step : m_at - std::min(m_at, step));
    }
}

bool DiskInspector::placeOf(const QString& text, std::uint64_t* at)
{
    const QString t = text.trimmed();
    const bool hex = t.startsWith(u"0x", Qt::CaseInsensitive);
    bool good = false;

    *at = hex ? t.mid(2).toULongLong(&good, 16) : t.toULongLong(&good, 10);

    return good;
}

QString DiskInspector::whyNotAt(const QString& text) const
{
    std::uint64_t at = 0;

    return !placeOf(text, &at) ? tr("A number such as 4096 or 0x1000.")
           : at >= m_size      ? tr("The file ends before that.")
                               : QString();
}

void DiskInspector::goTo(const QString& text)
{
    std::uint64_t at = 0;
    if (m_read && whyNotAt(text).isEmpty() && placeOf(text, &at))
    {
        read(at - at % kPart);
    }
}

} // namespace updraft::fleet_ui
