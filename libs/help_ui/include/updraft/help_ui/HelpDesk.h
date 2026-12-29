// +--------------------------------------------------------------------------------------------------+
// | File:        HelpDesk.h                                                                          |
// | Description: What the help window shows: the contents or what a search found, the open article,  |
// |              and the way back.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpBook.h"
#include "updraft/help_ui/Export.h"
#include "updraft/quick_style/RowsModel.h"

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::help_ui
{

// What the help window shows: the contents or what a search found, the open article, and the way back.
class UPDRAFT_HELP_UI_EXPORT HelpDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the window")
    Q_PROPERTY(updraft::quick_style::RowsModel* topics READ topics CONSTANT FINAL)   // text, line, group
    Q_PROPERTY(updraft::quick_style::RowsModel* related READ related CONSTANT FINAL) // text: what the article points at
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(QString topic READ topic NOTIFY topicChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY topicChanged FINAL)
    Q_PROPERTY(QString text READ text NOTIFY topicChanged FINAL) // without its last part, "See also": that is `related`
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY topicChanged FINAL)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY topicChanged FINAL)
public:
    explicit HelpDesk(const help::HelpBook& book, QObject* parent = nullptr); // which has to outlive it

    quick_style::RowsModel* topics() { return &m_topics; }

    quick_style::RowsModel* related() { return &m_related; }

    QString search() const { return m_search; }

    void setSearch(const QString& words);

    QString topic() const { return m_past.value(m_at); }

    QString title() const;
    QString text() const;

    bool canGoBack() const { return m_at > 0; }

    bool canGoForward() const { return m_at + 1 < m_past.size(); }

    Q_INVOKABLE void open(const QString& topic);  // nothing for one that isn't there
    Q_INVOKABLE void follow(const QString& link); // in the article: another one, or the web in a browser
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();

signals:
    void changed();
    void topicChanged();

private:
    void list();
    void show(int at);
    const help::HelpTopic* now() const;
    const help::HelpBook& m_book;
    quick_style::RowsModel m_topics;
    quick_style::RowsModel m_related;
    QString m_search;
    QStringList m_past; // the articles that were open, and those ahead after going back
    qsizetype m_at = -1;
};

} // namespace updraft::help_ui
