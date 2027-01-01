// +--------------------------------------------------------------------------------------------------+
// | File:        DiskFinder.h                                                                        |
// | Description: The folders of a machine whose names have a text in them, wherever they are: as a   |
// |              tree with nothing else in it but what leads to them.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/files/Messages.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/session_ui/Export.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// The folders of a machine whose names have a text in them, wherever they are: as a tree with nothing else in it but
// what leads to them. The machine searches and keeps what it found; here are some pages of it, which go and come as
// somebody scrolls. It is asked once typing pauses, not for each letter.
class UPDRAFT_SESSION_UI_EXPORT DiskFinder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DiskDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // as those of DiskTree
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(bool active READ active NOTIFY changed FINAL) // it is shown in place of the tree
    Q_PROPERTY(bool searching READ searching NOTIFY changed FINAL)
    Q_PROPERTY(bool none READ none NOTIFY changed FINAL) // nothing was found, and it is over
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
public:
    static constexpr int kPage = 200;  // folders
    static constexpr int kHeld = 4;    // pages
    static constexpr int kPause = 300; // ms without a key

    struct Asks
    {
        std::function<std::uint32_t(const std::string& text)> find; // "" = no longer
        std::function<std::uint32_t(const files::Messages::Page& question)> page;
    };

    explicit DiskFinder(Asks asks, QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    QString text() const { return m_text; }

    void setText(const QString& text);

    bool active() const { return !m_text.trimmed().isEmpty(); }

    bool searching() const { return m_pause.isActive() || m_finding != 0; }

    bool none() const { return active() && !searching() && m_count == 0; }

    QString state() const; // how far it is

    void setRoots(const std::vector<files::Entry>& roots);
    bool take(const files::Messages::Paged& page); // false: it was not asked for here
    void found(const files::Messages::Found& found);
    void searched(std::uint32_t id, const std::string& code);

    Q_INVOKABLE void begin();                    // at once
    Q_INVOKABLE void watch(int first, int last); // the rows in sight
    Q_INVOKABLE bool more(const QString& key);   // false: this row is a folder, not the others
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    void forget();
    void ask(const std::set<int>& pages);
    void askAgain();
    void show();
    std::vector<std::string> way(const std::string& path) const; // from its root on
    static QVariantMap row(const std::string& path, const QString& text, int depth, int sign, int glyph);

    Asks m_asks;
    QTimer m_pause;
    QString m_text;
    std::string m_sought; // what the machine was asked for
    std::uint32_t m_finding = 0;
    std::uint64_t m_looked = 0;
    std::uint32_t m_count = 0;
    bool m_more = false; // than it looks for
    QString m_why;
    std::vector<files::Entry> m_roots;
    int m_total = 0;
    std::map<int, std::vector<std::string>> m_pages;
    // pages come together: what is found in between moves all that stands below it
    std::map<int, std::vector<std::string>> m_coming;
    std::map<std::uint32_t, int> m_asked;
    bool m_stale = false; // there is more by now than what is shown or asked for
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui
