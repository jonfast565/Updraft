// +--------------------------------------------------------------------------------------------------+
// | File:        SavedKeysDesk.h                                                                     |
// | Description: "Your approval keys" on the page Keys: which are saved on this computer, whose they |
// |              are and since when; saving another and removing one.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/people_ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <functional>
#include <string>

namespace updraft::fleet_ui
{

// "Your approval keys" on the page Keys: which are saved on this computer, whose they are and since when; saving
// another and removing one. It says what is public about a key, never the key: a file is read when it is saved, and not
// kept while a question is open.
class UPDRAFT_PEOPLE_UI_EXPORT SavedKeysDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by KeysDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL) // where they are, and what that means
    Q_PROPERTY(QString whyNotAdd READ whyNotAdd NOTIFY changed FINAL)
    Q_PROPERTY(QString trouble READ trouble NOTIFY changed FINAL) // the list can't be read
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
public:
    using Pick = std::function<QString()>; // asks for a file; "" = cancelled
    explicit SavedKeysDesk(QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void refresh(); // another program may have saved or removed one

    RowsModel* rows() { return &m_rows; }

    QString inUse() const; // in a word or two, for the list of sections
    QString words() const;

    QString whyNotAdd() const { return m_whyNotAdd; }

    QString trouble() const { return m_trouble; }

    QString said() const { return m_said; }

    int saidTone() const { return int(m_tone); }

    Q_INVOKABLE void add();
    Q_INVOKABLE void remove(const QString& key);

signals:
    void changed();
    void saved(); // which keys there are is different now

private:
    static QString q(const std::string& s);
    static QString age(const std::string& added);
    static QString holderOf(const std::string& publicKey);

    void say(const QString& text, ui_style::Tone tone = ui_style::Tone::Danger);
    void save(const QString& file, const std::string& publicKey); // publicKey: the one that was looked at and agreed to
    void drop(const std::string& publicKey);
    static std::string publicKeyOf(const QString& row);

    Pick m_pick;
    SureQuestion::Ask m_ask;
    RowsModel m_rows;
    QString m_whyNotAdd;
    QString m_trouble;
    QString m_said;
    ui_style::Tone m_tone = ui_style::Tone::Neutral;
};

} // namespace updraft::fleet_ui
