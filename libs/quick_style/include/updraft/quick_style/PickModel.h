// +--------------------------------------------------------------------------------------------------+
// | File:        PickModel.h                                                                         |
// | Description: Names to tick: those that are known, and any other a person types, each checked as  |
// |              it is typed.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/RowsModel.h"

#include <QStringList>

#include <functional>

namespace updraft::quick_style
{

// Names to tick: those that are known, and any other a person types, each checked as it is typed.
class UPDRAFT_QUICK_STYLE_EXPORT PickModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by a form")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, ticked
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)                      // ticked
public:
    using Check = std::function<QString(const QString& name)>; // what is wrong with it, or ""
    explicit PickModel(Check check, QObject* parent = nullptr);

    void setTidy(std::function<QString(const QString&)> tidy)
    {
        m_tidy = std::move(tidy);
    } // such as upper case for KB numbers

    void setNames(std::function<QString(const QString&)> name)
    {
        m_name = std::move(name);
    } // what a person reads instead of an id

    void offer(const QStringList& known);  // what is ticked stays ticked
    void choose(const QStringList& names); // these and no others

    QStringList chosen() const { return m_on; }

    RowsModel* rows() { return &m_rows; }

    int count() const { return int(m_on.size()); }

    Q_INVOKABLE QString problem(const QString& typed) const;
    Q_INVOKABLE bool add(const QString& typed); // several, separated by spaces; false when one is wrong
    Q_INVOKABLE void toggle(const QString& name);

signals:
    void changed();

private:
    QStringList words(const QString& typed) const;
    void put();
    Check m_check;
    std::function<QString(const QString&)> m_tidy;
    std::function<QString(const QString&)> m_name;
    QStringList m_known;
    QStringList m_on;
    RowsModel m_rows;
};

} // namespace updraft::quick_style
