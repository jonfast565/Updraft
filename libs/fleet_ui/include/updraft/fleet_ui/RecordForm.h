#pragma once
#include "updraft/fleet/FieldProblem.h"
#include "updraft/fleet_ui/RowsModel.h"
#include "updraft/fleet_ui/SendForm.h"

#include <QVariantMap>

#include <functional>
#include <optional>

namespace updraft::fleet_ui {

// The entries of a list that is being filled in, one of them chosen, and the list as it was before something was taken away.
template <class Entry> class Records {
public:
    struct Item { int id; Entry entry; };
    const QList<Item> &items() const { return m_items; }
    int count() const { return int(m_items.size()); }
    int at() const { return indexOf(m_chosen); }                      // the chosen one's place, -1 when the list is empty
    int chosen() const { return m_chosen; }
    void choose(int id) { if (indexOf(id) >= 0) m_chosen = id; }
    Entry *find(int id) { const int i = indexOf(id); return i < 0 ? nullptr : &m_items[i].entry; }
    Entry *current() { return find(m_chosen); }
    const Entry *current() const { const int i = at(); return i < 0 ? nullptr : &m_items[i].entry; }
    void add(Entry e)                                                 // after the chosen one, and chosen
    {
        m_items.insert(at() + 1, {m_next, std::move(e)});
        m_chosen = m_next++;
    }
    void put(const QList<Entry> &all)
    {
        m_items.clear();
        for (const Entry &e : all) m_items.append({m_next++, e});
        m_chosen = m_items.isEmpty() ? 0 : m_items.first().id;
    }
    void remove()
    {
        const int i = at();
        if (i < 0) return;
        m_items.removeAt(i);
        m_chosen = m_items.isEmpty() ? 0 : m_items[std::min(i, count() - 1)].id;
    }
    void keep() { m_before = {m_items, m_chosen}; }
    void restore()
    {
        if (!m_before) return;
        std::tie(m_items, m_chosen) = *m_before;
        m_before.reset();
    }

private:
    int indexOf(int id) const
    {
        for (int i = 0; i < m_items.size(); ++i) if (m_items[i].id == id) return i;
        return -1;
    }
    QList<Item> m_items;
    int m_chosen = 0, m_next = 1;
    std::optional<std::pair<QList<Item>, int>> m_before;
};

// A command that is a list of entries: the list with what is wrong with each, and the fields of the chosen one by the
// names they have in the file. The checks are the parser's own (fleet::FieldProblem); this only puts them at the field.
class UPDRAFT_FLEET_UI_EXPORT RecordForm : public SendForm {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel *records READ records CONSTANT FINAL)    // text, line, tone
    Q_PROPERTY(QString record READ record NOTIFY changed FINAL)                      // the key of the chosen one, "" for none
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed FINAL)                  // of its fields: only those it has now
    Q_PROPERTY(QVariantMap problems READ problems NOTIFY changed FINAL)              // of what is filled in
    Q_PROPERTY(QVariantMap labels READ labels CONSTANT FINAL)
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY changed FINAL)                // field: [{value, text}]
    Q_PROPERTY(QVariantMap offers READ offers NOTIFY changed FINAL)                  // field: names that are known
    Q_PROPERTY(QString listName READ listName CONSTANT FINAL)
    Q_PROPERTY(QString whyNotAdd READ whyNotAdd NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)                          // what came of opening, saving or removing
    Q_PROPERTY(bool noteBad READ noteBad NOTIFY changed FINAL)
    Q_PROPERTY(bool undoable READ undoable NOTIFY changed FINAL)
public:
    using Pick = std::function<QString()>;                                           // asks for a file; "" for none
    explicit RecordForm(const QString &what, QObject *parent = nullptr);             // "Virtual machines": names the files
    void setPicks(Pick open, Pick save) { m_open = std::move(open); m_save = std::move(save); }

    bool wide() const override { return true; }
    QString problem() const override;
    RowsModel *records() { return &m_rows; }
    QString note() const { return m_note; }
    bool noteBad() const { return m_noteBad; }
    bool undoable() const { return m_undoable; }
    QVariantMap problems() const;

    virtual QString record() const = 0;
    virtual QVariantMap values() const = 0;
    virtual QVariantMap labels() const = 0;
    virtual QVariantMap choices() const = 0;
    virtual QVariantMap offers() const = 0;
    virtual QString listName() const = 0;
    virtual QString whyNotAdd() const = 0;

    Q_INVOKABLE void set(const QString &field, const QVariant &value);
    Q_INVOKABLE void choose(const QString &record);
    Q_INVOKABLE void add();
    Q_INVOKABLE void duplicate();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void undo();                                                         // the last removing or opening
    Q_INVOKABLE void open();
    Q_INVOKABLE void save();                                                         // only what the parser takes
    void openFile(const QString &path);
    void saveFile(const QString &path);

    static QVariantMap choice(const QString &value, const QString &text) { return {{"value", value}, {"text", text}}; }
    static QString nextName(const QString &name, const QStringList &taken);          // lab09 -> lab10

protected:
    struct Row { QString key, title, summary; };
    virtual QList<Row> list() const = 0;
    virtual fleet::FieldProblems check(int index) const = 0;
    virtual QString valueOf(int index, const QString &field) const = 0;              // "" for what is not filled in
    virtual void put(const QString &field, const QVariant &value) = 0;
    virtual void pick(int id) = 0;
    virtual void addNew() = 0;
    virtual void addCopy() = 0;
    virtual void drop() = 0;                                                         // the chosen one, to be had back
    virtual void takeBack() = 0;
    virtual QString read(const QString &path) = 0;                                   // why not; nothing is changed then
    virtual std::string text() const = 0;
    virtual int count() const = 0;
    virtual QString problemText(const QString &field, const QString &value, const QString &text) const;
    void refresh();                                                                  // the rows, and says so
    void say(const QString &note, bool bad = false);
    void touched();                                                                  // edited: the note is old, and there is nothing to undo

private:
    struct Fault { QString field, text; bool missing; };
    QList<Fault> faults(int index) const;
    QString line(const Fault &f) const;
    RowsModel m_rows;
    Pick m_open, m_save;
    QString m_note;
    bool m_noteBad = false, m_undoable = false;
};

} // namespace updraft::fleet_ui
