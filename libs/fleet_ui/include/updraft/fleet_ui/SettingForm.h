#pragma once
#include "updraft/fleet_ui/PickModel.h"
#include "updraft/fleet_ui/SettingShape.h"

namespace updraft::fleet_ui {

// One setting being changed: the control that fits it, checked as it is typed by the rules of the server and of the agent. What the
// setting has beside the fields here is kept as it is, and named.
class UPDRAFT_FLEET_UI_EXPORT SettingForm : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineSettingsDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString where READ where NOTIFY changed FINAL)                    // for whom, and how many machines that is
    Q_PROPERTY(int kind READ kind NOTIFY changed FINAL)
    Q_PROPERTY(bool byPerson READ byPerson NOTIFY changed FINAL)
    Q_PROPERTY(QString path READ path NOTIFY changed FINAL)                      // its name in agent.json
    Q_PROPERTY(QString hint READ hint NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)                // of what is typed in the one field
    Q_PROPERTY(QStringList options READ options NOTIFY changed FINAL)
    Q_PROPERTY(int option READ option WRITE setOption NOTIFY changed FINAL)      // -1 until one is chosen
    Q_PROPERTY(updraft::fleet_ui::PickModel *names READ names CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel *entries READ entries CONSTANT FINAL)   // text, line, tone
    Q_PROPERTY(updraft::quick_style::RowsModel *parts READ parts CONSTANT FINAL)    // label, kind, text, problem, hint, options, option
    Q_PROPERTY(QString entry READ entry NOTIFY changed FINAL)                    // the chosen one
    Q_PROPERTY(QString entryKind READ entryKind NOTIFY changed FINAL)            // "Product"
    Q_PROPERTY(bool listed READ listed NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotAdd READ whyNotAdd NOTIFY changed FINAL)
    Q_PROPERTY(QString kept READ kept NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
public:
    using Json = base::Json;
    enum Kind { Options, Text, Names, Parts };
    Q_ENUM(Kind)
    enum PartKind { PartText = SettingPart::Text, PartNumber = SettingPart::Number, PartChoice = SettingPart::Choice, PartDays = SettingPart::Days, PartLines = SettingPart::Lines };
    Q_ENUM(PartKind)
    using Save = std::function<void(const Json &value)>;
    explicit SettingForm(QObject *parent = nullptr);

    void begin(const SettingsSchema::Entry &entry, const Json &now, const QString &where, const QStringList &offers, Save save);
    void know(const QMap<QString, QStringList> &answers);                    // for the parts, by key: what machines have; may come later
    void answer(const QString &why);                                             // what the server said to it; "" = taken
    Json value() const;                                                          // null while something is missing or wrong

    QString title() const;
    QString where() const { return m_where; }
    int kind() const;
    bool byPerson() const { return m_entry && m_entry->part == SettingsSchema::Part::Protected; }
    QString path() const { return m_entry ? QString::fromLatin1(m_entry->path) : QString(); }
    QString hint() const;
    QString text() const { return m_text; }
    void setText(const QString &text);
    QString problem() const;
    QStringList options() const;
    int option() const { return m_option; }
    void setOption(int option);
    PickModel *names() { return &m_names; }
    RowsModel *entries() { return &m_entries; }
    RowsModel *parts() { return &m_parts; }
    QString entry() const { return QString::number(m_at); }
    QString entryKind() const { return m_shape ? m_shape->entry : QString(); }
    bool listed() const { return m_shape && m_shape->layout != SettingShape::One; }
    QString whyNotAdd() const;
    QString kept() const;
    QString refused() const { return m_refused; }
    QString whyNot() const;

    Q_INVOKABLE void setPart(const QString &key, const QString &text);
    Q_INVOKABLE void setDay(const QString &key, const QString &day, bool on);
    Q_INVOKABLE void choose(const QString &entry);
    Q_INVOKABLE void add();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void save();
    Q_INVOKABLE void close();

signals:
    void changed();
    void asked();
    void finished();

private:
    struct Item { int id; QString name; Json value; QMap<QString, QString> typed; };   // typed: as it stands in the fields
    static constexpr const char *kName = "=name";                                // the field for an entry's own name
    void take(const Json &now);
    Item *current();
    const Item *current() const { return const_cast<SettingForm *>(this)->current(); }
    QString typed(const Item &i, const SettingPart &p) const { return i.typed.contains(p.key) ? i.typed.value(p.key) : p.read(i.value); }
    bool has(const Item &i, const SettingPart &p) const { return !p.has || p.has(i.value); }
    QString nameProblem(const Item &i) const;
    QString itemProblem(const Item &i, bool missing) const;                      // missing: also what is not filled in
    QString itemTitle(const Item &i) const;
    Json built() const;
    void showParts();
    void touched();
    const SettingsSchema::Entry *m_entry = nullptr;
    const SettingShape *m_shape = nullptr;
    PickModel m_names;
    RowsModel m_entries, m_parts;
    QList<Item> m_items;
    int m_at = 0, m_next = 1, m_option = -1;
    QMap<QString, QStringList> m_known;
    QString m_where, m_text, m_refused;
    bool m_busy = false;
    Save m_save;
};

} // namespace updraft::fleet_ui
