// +--------------------------------------------------------------------------------------------------+
// | File:        DiskInspector.h                                                                     |
// | Description: One file of a machine looked at more closely: what its system knows about it, and   |
// |              what is in it, as text or byte by byte.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/files/Messages.h"
#include "updraft/session_ui/Export.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::fleet_ui
{

// One file of a machine looked at more closely: what its system knows about it, and what is in it, as text or byte by
// byte. Only the part that is shown is asked for, and only once somebody wants to see it: the machine writes that down.
class UPDRAFT_SESSION_UI_EXPORT DiskInspector : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DiskDesk")
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL) // "": nothing is chosen
    Q_PROPERTY(QString path READ path NOTIFY changed FINAL)
    Q_PROPERTY(int glyph READ glyph NOTIFY changed FINAL)
    Q_PROPERTY(View view READ view WRITE setView NOTIFY changed FINAL)
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)        // why there is nothing to see
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL) // {name, value}
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL)
    Q_PROPERTY(QStringList lines READ lines NOTIFY changed FINAL)           // bytes: where, in hex, as letters
    Q_PROPERTY(int across READ across WRITE setAcross NOTIFY changed FINAL) // bytes in a line
    Q_PROPERTY(QString where READ where NOTIFY changed FINAL)               // "64 KiB to 128 KiB of 3 MiB"
    Q_PROPERTY(bool parts READ parts NOTIFY changed FINAL)                  // it is longer than what is shown at once
    Q_PROPERTY(bool before READ before NOTIFY changed FINAL)
    Q_PROPERTY(bool after READ after NOTIFY changed FINAL)
public:
    enum View
    {
        Details,
        Text,
        Bytes
    };
    Q_ENUM(View)

    enum State
    {
        Nothing,
        Loading,
        Filled,
        Empty,
        NoText, // it has bytes that no text has
        Failed
    };
    Q_ENUM(State)

    static constexpr std::uint32_t kPart = files::Messages::Peek::kMost;

    struct Ask
    {
        std::function<std::uint32_t(const std::string& path)> inspect;
        std::function<std::uint32_t(const std::string& path, std::uint64_t at, std::uint32_t most)> peek;
    };

    explicit DiskInspector(Ask ask, QObject* parent = nullptr);

    QString name() const { return m_name; }

    QString path() const { return QString::fromStdString(m_path); }

    int glyph() const;

    View view() const { return m_view; }

    void setView(View view);
    State state() const;
    QString note() const;
    QVariantList facts() const;
    QString text() const;
    QStringList lines() const;

    int across() const { return m_across; }

    void setAcross(int bytes);
    QString where() const;

    bool parts() const { return m_read && m_size > kPart; }

    bool before() const { return m_read && m_at > 0; }

    bool after() const { return m_read && m_at + m_bytes.size() < m_size; }

    void show(const std::string& path, const files::Entry& entry);
    void clear();
    void inspected(const files::Messages::Inspected& what, const QString& code);
    void part(const files::Messages::Part& part, const QString& code);

    Q_INVOKABLE void go(int parts);                        // back or on by so many
    Q_INVOKABLE QString whyNotAt(const QString& at) const; // a place to go to: "4096" or "0x1000"
    Q_INVOKABLE void goTo(const QString& at);
    Q_INVOKABLE void again();

signals:
    void changed();

private:
    static bool placeOf(const QString& text, std::uint64_t* at);

    bool hasBytes() const { return m_entry.kind == files::Entry::Kind::File; }

    void ask();
    void read(std::uint64_t at);

    Ask m_ask;
    QTimer m_soon; // whoever runs through a list with the arrow keys asks for nothing on the way
    View m_view = Details;
    int m_across = 16;
    std::string m_path;
    QString m_name;
    files::Entry m_entry;
    files::Facts m_facts;
    std::uint32_t m_inspecting = 0;
    std::uint32_t m_peeking = 0;
    bool m_known = false;
    bool m_read = false;
    QString m_whyNot;
    QString m_whyNotRead;
    std::uint64_t m_at = 0;
    std::uint64_t m_size = 0;
    std::string m_bytes;
};

} // namespace updraft::fleet_ui
