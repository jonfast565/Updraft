#include "OwnComputer.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Host.h"

namespace updraft::legacy
{

OwnComputer::OwnComputer(Common& common)
    : m_common(common)
{}

// As the server takes it: one line of UTF-8, 100 characters at most. A name in this system's own letters that is no
// UTF-8 loses those.
std::string OwnComputer::reportedName(const std::string& name, Charset::Name charset)
{
    std::string plain;

    for (const char c : Charset::toUtf8(name, charset))
    {
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F)
        {
            plain += c;
        }
    }

    return base::Text::trimmed(base::Text::leftUtf16(plain, 100));
}

// Its texts are in this system's own letters.
ComputerDetails OwnComputer::details() const
{
    ComputerDetails details = m_common.host.details();
    details.name = m_common.host.machineName();
    details.system = m_common.host.systemName();

    for (std::string* text :
    {
        &details.name, &details.maker, &details.model, &details.serial, &details.system, &details.processor,
        &details.user
    })
    {
        *text = reportedName(*text, m_common.host.charset());
    }

    return details;
}

DiskReport OwnComputer::disks() const
{
    DiskReport out;

    for (const Host::Volume& v : m_common.host.volumes())
    {
        out.add(reportedName(v.shown, m_common.host.charset()), v.system, v.totalGb, v.usedGb);
    }

    return out;
}

} // namespace updraft::legacy
