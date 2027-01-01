// +--------------------------------------------------------------------------------------------------+
// | File:        DiskOrders.h                                                                        |
// | Description: Makes the operations that a person asks for in the Files window: where from, where  |
// |              to, and what they are asked before.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "DiskHost.h"
#include "DiskMay.h"

#include <QCoreApplication>
#include <QList>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// Makes the operations that a person asks for in the Files window: where from, where to, and what they are asked
// before.
class DiskOrders
{
    Q_DECLARE_TR_FUNCTIONS(updraft::fleet_ui::DiskOrders)
public:
    // Where files come from and go to on this computer; "" or nothing: the person thought better of it.
    struct Choose
    {
        std::function<QStringList()> files;
        std::function<QString(const QString& title)> folder;
    };

    DiskOrders(DiskHost& host, const DiskMay& may)
        : m_host(host),
          m_may(may)
    {}

    void setChoose(Choose choose) { m_choose = std::move(choose); }

    QString carried() const;

    const std::vector<std::string>& carries() const { return m_carried; }

    void carry();
    void dropCarried();
    void putHere(bool move);
    void getAll(const std::vector<std::string>& paths);
    void sendFiles();
    void sendFolder();
    void sendUrls(const QList<QUrl>& urls);
    void askDelete();
    void onMeasured(const files::Messages::Measured& measured, const QString& code);
    void clear();

private:
    static constexpr std::size_t kApart = 50; // files that each get an operation, so that they travel side by side

    void send(const QStringList& files);
    // Runs it with `replace` once the person said so, or at once when nothing is there already.
    void unlessThere(const std::vector<std::string>& names, const std::function<void(bool replace)>& go);
    void askToReplace(const QStringList& there, const QString& where, const std::function<void(bool replace)>& go);

    DiskHost& m_host;
    const DiskMay& m_may;
    Choose m_choose;
    std::vector<std::string> m_carried;
    std::vector<std::string> m_deleting; // that are being counted
    std::uint32_t m_measuring = 0;
};

} // namespace updraft::fleet_ui
