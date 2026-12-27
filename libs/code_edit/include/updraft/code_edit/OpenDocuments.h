// +--------------------------------------------------------------------------------------------------+
// | File:        OpenDocuments.h                                                                     |
// | Description: The scripts open in one window, as its tabs.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/code_edit/Export.h"

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace updraft::code_edit
{

// The scripts open in one window, as its tabs. Each has a desk of its own, which keeps its text and everything about
// it. There is always one, and one of them is in front.
class UPDRAFT_CODE_EDIT_EXPORT OpenDocuments : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the window's class")
    Q_PROPERTY(int current READ current NOTIFY currentChanged FINAL)
    Q_PROPERTY(QString title READ frontTitle NOTIFY titleChanged FINAL) // as the tab in front says it
public:
    enum Role
    {
        Desk = Qt::UserRole,
        Title,
        Edited,
        Place
    };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_desks.size()); }

    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString frontTitle() const { return title(current()); }

    int current() const { return int(m_desks.indexOf(m_front)); }

    Q_INVOKABLE void choose(int i);
    Q_INVOKABLE void step(int by); // round and round
    Q_INVOKABLE void
    close(int i); // asks about unsaved text there; the last one closes the window and leaves an empty one
    Q_INVOKABLE bool mayClose(); // the window: false when a script asks first, and closeNow() may follow
    Q_INVOKABLE virtual void startNew() = 0;

signals:
    void currentChanged();
    void titleChanged();
    void closeNow();             // the window
    void leaving(QObject* desk); // its tab was closed

protected:
    struct About
    {
        QString title;
        QString place;
        bool edited = false;
    };

    virtual About about(const QObject* desk) const = 0;
    virtual bool settled(QObject* desk) = 0;           // false: it asks about unsaved text first, and free() may follow
    virtual bool blank(const QObject* desk) const = 0; // nothing in it that anyone would miss
    void add(QObject* desk);                           // behind the others, and in front of the person
    void drop(QObject* desk);                          // without a question; not the only one
    void renamed();                                    // a title or whether it is edited
    void free(QObject* desk);                          // what was unsaved there is saved or given up
    bool isOpen(const QString& path, const QObject* but) const;
    bool showOpen(const QString& path); // in front, when it is open already

    const QList<QObject*>& desks() const { return m_desks; }

    QObject* front() const { return m_front; }

private:
    void show(QObject* desk);
    bool askAll();
    void closeWindow();
    QString title(int row) const;
    QList<QObject*> m_desks;
    // whose tab goes once it is free
    QObject* m_front = nullptr;
    QObject* m_closing = nullptr;
    bool m_all = false;  // the window is closing: the next one that is unsaved asks
    bool m_last = false; // because its last tab was closed
};

} // namespace updraft::code_edit
