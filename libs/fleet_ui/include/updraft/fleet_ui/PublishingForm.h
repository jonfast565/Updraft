// +--------------------------------------------------------------------------------------------------+
// | File:        PublishingForm.h                                                                    |
// | Description: "Publishing" in Settings: where approved policies go.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/ui_style/Theme.h"

#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// "Publishing" in Settings: where approved policies go. Each field is checked by publish::Destination as it is edited.
// A GitHub token comes in with save() and goes to the secret store; it is never kept here.
class UPDRAFT_FLEET_UI_EXPORT PublishingForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SettingsDesk")
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY changed FINAL)
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY changed FINAL)
    Q_PROPERTY(QString repo READ repo WRITE setRepo NOTIFY changed FINAL)
    Q_PROPERTY(QString branch READ branch WRITE setBranch NOTIFY changed FINAL)
    Q_PROPERTY(QString api READ api WRITE setApi NOTIFY changed FINAL)
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed
                   FINAL) // by Field, "" for one that is good or was not touched yet
    Q_PROPERTY(QString tokenHint READ tokenHint NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(bool edited READ edited NOTIFY changed FINAL) // and not saved yet
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
public:
    using Kind = publish::Destination::Kind;

    enum Place
    {
        ByHand = int(Kind::None),
        Folder = int(Kind::Folder),
        GitHub = int(Kind::GitHub),
        Server = int(Kind::Server)
    };
    Q_ENUM(Place)

    enum Field
    {
        FolderField,
        PathField,
        RepoField,
        BranchField,
        ApiField,
        FieldCount
    };
    Q_ENUM(Field)
    using Pick = std::function<QString(const QString& from)>; // asks for a folder; "" = cancelled
    explicit PublishingForm(QObject* parent = nullptr);
    void setPublishing(Publishing* publishing); // not owned
    void setServer(const QString& address);     // the one the console is connected to

    void setPick(Pick pick) { m_pick = std::move(pick); }

    static QStringList kinds();

    int kind() const { return int(m_kind); }

    void setKind(int kind);

    QString folder() const { return m_texts[FolderField]; }

    void setFolder(const QString& t) { edit(FolderField, t); }

    QString path() const { return m_texts[PathField]; }

    void setPath(const QString& t) { edit(PathField, t); }

    QString repo() const { return m_texts[RepoField]; }

    void setRepo(const QString& t) { edit(RepoField, t); }

    QString branch() const { return m_texts[BranchField]; }

    void setBranch(const QString& t) { edit(BranchField, t); }

    QString api() const { return m_texts[ApiField]; }

    void setApi(const QString& t) { edit(ApiField, t); }

    QStringList problems() const;
    QString tokenHint() const;
    QString whyNot() const;
    bool edited() const;

    bool busy() const { return m_busy; }

    QString said() const { return m_said; }

    int saidTone() const { return int(m_tone); }

    QString now() const; // where they go today, in a word or two

    Q_INVOKABLE QString tokenProblem(const QString& token) const; // "" also for none: then the saved one stays
    Q_INVOKABLE void chooseFolder();
    Q_INVOKABLE void save(const QString& token); // and reads what is published there
    Q_INVOKABLE void undo();

    void forget() { emit wiped(); } // a token that was typed and not saved

signals:
    void changed();
    void wiped(); // the field for the token is to be emptied

private:
    static QString q(const std::string& s);

    void fill();
    void edit(Field field, const QString& text);
    void say(const QString& text, ui_style::Tone tone);
    void answered(const QString& problem);
    publish::Destination entered() const;
    QString problemOf(Field field) const; // alone, whatever the others hold

    QPointer<Publishing> m_publishing;
    Pick m_pick;
    Kind m_kind = Kind::None;
    QStringList m_texts = QStringList(FieldCount);
    QSet<int> m_touched;
    QString m_server;
    QString m_said;
    ui_style::Tone m_tone = ui_style::Tone::Neutral;
    bool m_edited = false;
    bool m_busy = false;
};

} // namespace updraft::fleet_ui
