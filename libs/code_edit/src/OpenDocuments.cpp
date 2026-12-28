#include "updraft/code_edit/OpenDocuments.h"

#include <QFileInfo>

#include <utility>

namespace updraft::code_edit
{

QHash<int, QByteArray> OpenDocuments::roleNames() const
{
    return { { Desk, "desk" }, { Title, "title" }, { Edited, "edited" }, { Place, "place" } };
}

QVariant OpenDocuments::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_desks.size())
    {
        return {};
    }

    QObject* desk = m_desks[index.row()];

    if (role == Desk)
    {
        return QVariant::fromValue(desk);
    }

    if (role == Title || role == Qt::DisplayRole)
    {
        return title(index.row());
    }

    if (role == Edited)
    {
        return about(desk).edited;
    }

    return role == Place ? QVariant(about(desk).place) : QVariant();
}

// Files of the same name say their folder, scripts without a file are numbered.
QString OpenDocuments::title(int row) const
{
    const About own = about(m_desks[row]);
    int same = 0;
    int before = 0;

    for (int i = 0; i < m_desks.size(); ++i)
    {
        const About other = about(m_desks[i]);
        if (i == row || other.title != own.title || other.place.isEmpty() != own.place.isEmpty())
        {
            continue;
        }

        ++same;
        before += i < row;
    }

    if (same == 0)
    {
        return own.title;
    }

    if (!own.place.isEmpty())
    {
        return QStringLiteral("%1 (%2)").arg(own.title, QFileInfo(QFileInfo(own.place).path()).fileName());
    }

    return before ? QStringLiteral("%1 %2").arg(own.title).arg(before + 1) : own.title;
}

void OpenDocuments::renamed()
{
    emit dataChanged(index(0), index(int(m_desks.size()) - 1));
    emit titleChanged();
}

void OpenDocuments::add(QObject* desk)
{
    desk->setParent(this);
    beginInsertRows({}, int(m_desks.size()), int(m_desks.size()));
    m_desks << desk;

    if (!m_front)
    {
        m_front = desk; // before anything reads it
    }

    endInsertRows();
    renamed();
    show(desk);
}

void OpenDocuments::show(QObject* desk)
{
    if (desk == m_front)
    {
        return;
    }

    m_front = desk;
    emit currentChanged();
    emit titleChanged();
}

// Another one is in front before it goes, so that nothing on screen is left with a desk that is gone.
void OpenDocuments::drop(QObject* desk)
{
    const int i = int(m_desks.indexOf(desk));

    if (i < 0 || m_desks.size() < 2)
    {
        return;
    }

    if (desk == m_front)
    {
        show(m_desks[i + 1 < m_desks.size() ? i + 1 : i - 1]);
    }

    emit leaving(desk);
    beginRemoveRows({}, i, i);
    m_desks.removeAt(i);
    endRemoveRows();
    desk->deleteLater(); // after its view
    renamed();
    emit currentChanged(); // the same one, elsewhere in the row
}

void OpenDocuments::choose(int i)
{
    if (i >= 0 && i < m_desks.size())
    {
        show(m_desks[i]);
    }
}

void OpenDocuments::step(int by)
{
    const int n = int(m_desks.size());

    choose(((current() + by) % n + n) % n);
}

void OpenDocuments::close(int i)
{
    if (i < 0 || i >= m_desks.size())
    {
        return;
    }

    if (m_desks.size() == 1)
    {
        m_last = true;

        if (askAll())
        {
            closeWindow();
        }

        return;
    }

    QObject* desk = m_desks[i];

    m_all = false;
    m_closing = nullptr;
    show(desk); // whose text it asks about is on screen

    if (settled(desk))
    {
        return drop(desk);
    }

    m_closing = desk;
}

bool OpenDocuments::mayClose()
{
    m_last = false;
    return askAll();
}

void OpenDocuments::closeWindow()
{
    if (QObject* old = m_front; m_last && !blank(old))
    {
        startNew();
        drop(old);
    }

    emit closeNow();
}

// One after the other. A tab with nothing in it is not kept for the next time.
bool OpenDocuments::askAll()
{
    m_closing = nullptr;
    m_all = false;

    QObject* was = m_front;

    for (QObject* desk : QList<QObject*>(m_desks))
    {
        show(desk);

        if (settled(desk))
        {
            continue;
        }

        m_all = true;
        return false;
    }

    show(was);

    for (QObject* desk : QList<QObject*>(m_desks))
    {
        if (blank(desk))
        {
            drop(desk);
        }
    }

    return true;
}

void OpenDocuments::free(QObject* desk)
{
    if (std::exchange(m_closing, nullptr) == desk)
    {
        return drop(desk);
    }

    if (m_all && askAll())
    {
        closeWindow();
    }
}

bool OpenDocuments::isOpen(const QString& path, const QObject* but) const
{
    for (const QObject* desk : m_desks)
    {
        if (const QString own = about(desk).place; desk != but && !own.isEmpty() && QFileInfo(own) == QFileInfo(path))
        {
            return true;
        }
    }

    return false;
}

bool OpenDocuments::showOpen(const QString& path)
{
    for (QObject* desk : m_desks)
    {
        const QString own = about(desk).place;
        if (own.isEmpty() || QFileInfo(own) != QFileInfo(path))
        {
            continue;
        }

        show(desk);
        return true;
    }

    return false;
}

} // namespace updraft::code_edit
