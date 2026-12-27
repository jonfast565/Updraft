// +--------------------------------------------------------------------------------------------------+
// | File:        SettingForm.h                                                                       |
// | Description: settings::SettingEditor for a window: the setting that is being changed, with the   |
// |              control that fits it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/PickModel.h"
#include "updraft/settings/SettingEditor.h"
#include "updraft/settings_ui/Export.h"

#include <QMap>
#include <QString>

namespace updraft::settings_ui
{

using quick_style::PickModel;
using quick_style::RowsModel;

// settings::SettingEditor for a window: the setting that is being changed, with the control that fits it.
class UPDRAFT_SETTINGS_UI_EXPORT SettingForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by a page of settings")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString where READ where NOTIFY changed FINAL) // for whom, and how many machines that is
    Q_PROPERTY(int kind READ kind NOTIFY changed FINAL)
    Q_PROPERTY(bool byPerson READ byPerson NOTIFY changed FINAL)
    Q_PROPERTY(QString path READ path NOTIFY changed FINAL) // its name in agent.json
    Q_PROPERTY(QString hint READ hint NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(QStringList known READ known NOTIFY changed FINAL) // likely answers for that text
    Q_PROPERTY(int look READ look NOTIFY changed FINAL)           // whether the system's dialog can choose it
    Q_PROPERTY(bool set READ isSet NOTIFY changed FINAL)          // Secret, File: there is one already
    Q_PROPERTY(QString file READ file NOTIFY changed FINAL)       // File: the one that was chosen
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL) // of what is typed in the one field
    Q_PROPERTY(QStringList options READ options NOTIFY changed FINAL)
    Q_PROPERTY(int option READ option WRITE setOption NOTIFY changed FINAL) // -1 until one is chosen
    Q_PROPERTY(updraft::quick_style::PickModel* names READ names CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* entries READ entries CONSTANT FINAL) // text, line, tone
    Q_PROPERTY(updraft::quick_style::RowsModel* parts READ parts CONSTANT
                   FINAL)                                     // label, kind, text, problem, hint, options, option, file
    Q_PROPERTY(QString entry READ entry NOTIFY changed FINAL) // the chosen one
    Q_PROPERTY(QString entryKind READ entryKind NOTIFY changed FINAL) // "Product"
    Q_PROPERTY(bool listed READ listed NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotAdd READ whyNotAdd NOTIFY changed FINAL)
    Q_PROPERTY(QString kept READ kept NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb CONSTANT FINAL)
public:
    using Json = base::Json;
    using Part = settings::SettingPart;

    enum Kind
    {
        Options,
        Text,
        Names,
        Parts,
        Secret,
        File
    }; // as in SettingEditor
    Q_ENUM(Kind)

    enum PartKind
    {
        PartText = Part::Text,
        PartNumber = Part::Number,
        PartChoice = Part::Choice,
        PartDays = Part::Days,
        PartLines = Part::Lines,
        PartSecret = Part::Secret,
        PartBlock = Part::Block
    };
    Q_ENUM(PartKind)

    enum Look
    {
        Typed,
        AFile,
        AFolder
    };
    Q_ENUM(Look)

    enum For
    {
        Fleet,
        ThisComputer
    }; // ThisComputer: nobody signs, and what is here can be looked at

    using Save = std::function<void(const Json& value)>;
    using Pick = std::function<QString(Look)>; // the system's dialog; "" = none chosen
    explicit SettingForm(QObject* parent = nullptr, For whom = Fleet);

    void setPick(Pick pick) { m_pick = std::move(pick); } // tests

    void begin(const SettingsSchema::Entry& entry, const Json& now, const QString& where, const QStringList& offers,
               Save save);
    // What machines have: for the parts by key, for a setting of one text or of names under "". May come later.
    void know(const QMap<QString, QStringList>& answers);
    void answer(const QString& why); // what came of it; "" = taken

    Json value() const { return m_busy ? Json() : m_editor.value(); } // null while something is missing or wrong

    QString title() const;

    QString where() const { return m_where; }

    int kind() const { return int(m_editor.kind()); }

    bool byPerson() const
    {
        return m_whom == Fleet && m_editor.entry() && m_editor.entry()->part == SettingsSchema::Part::Protected;
    }

    QString path() const { return m_editor.entry() ? QString::fromLatin1(m_editor.entry()->path) : QString(); }

    QString hint() const;

    QString text() const { return m_text; }

    void setText(const QString& text);

    QStringList known() const { return m_known.value(QString()); }

    int look() const;

    bool isSet() const { return m_editor.isSet(); }

    QString file() const { return m_file; }

    QString problem() const;
    QStringList options() const;

    int option() const { return m_editor.option(); }

    void setOption(int option);

    PickModel* names() { return &m_names; }

    RowsModel* entries() { return &m_entries; }

    RowsModel* parts() { return &m_parts; }

    QString entry() const { return QString::number(m_editor.chosen()); }

    QString entryKind() const;

    bool listed() const { return m_editor.listed(); }

    QString whyNotAdd() const { return QString::fromStdString(m_editor.whyNotAdd()); }

    QString kept() const;

    QString refused() const { return m_refused; }

    QString whyNot() const;

    QString verb() const { return m_whom == Fleet ? tr("Save") : tr("Use"); } // on this computer, saving comes after it

    Q_INVOKABLE void setPart(const QString& key, const QString& text);
    Q_INVOKABLE void setDay(const QString& key, const QString& day, bool on);
    Q_INVOKABLE void choose(const QString& entry);
    Q_INVOKABLE void add();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void browse(); // for the one text, or the File
    Q_INVOKABLE void browsePart(const QString& key);
    Q_INVOKABLE void loadPart(const QString& key); // a text field takes what is in a file
    Q_INVOKABLE void save();
    Q_INVOKABLE void close();

signals:
    void changed();
    void asked();
    void finished();

private:
    static QString q(const std::string& s);
    static QStringList list(const std::vector<std::string>& all);

    void offerNames();
    void showParts();
    static QVariantMap entryRow(const settings::SettingEditor::Row& row);
    QVariantMap partRow(const settings::SettingEditor::Field& field) const;
    void touched();
    settings::SettingEditor m_editor;
    For m_whom;
    PickModel m_names;
    RowsModel m_entries;
    RowsModel m_parts;
    QMap<QString, QStringList> m_known;
    QStringList m_offers;
    QString m_where;
    QString m_text;
    QString m_file;
    QString m_fileProblem;
    QString m_loadProblem;
    QString m_refused;
    bool m_busy = false;
    Pick m_pick;
    Save m_save;
};

} // namespace updraft::settings_ui
