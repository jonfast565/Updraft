#include "AuditVerb.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/AuditQuery.h"
#include "updraft/fleet/Removed.h"

#include <iostream>
#include <map>
#include <string>

int AuditVerb::run() const
{
    using updraft::fleet::AuditPage;
    std::string why;
    std::map<std::string, std::string> query;

    for (const char* name : { "after", "limit" })
    {
        if (m_p.isSet(name))
        {
            query[name] = m_p.value(name);
        }
    }

    if (!updraft::fleet::AuditQuery::parse(m_p.value("after"), m_p.value("limit"), &why))
    {
        std::cerr << "error: --" << why << "\n";
        return kUsage;
    }

    std::cerr << "The server's own record. Whoever runs the server can change it, so it can be wrong or incomplete.\n";

    for (bool first = true;; first = false)
    {
        const auto answer = m_admin.call("GET", "/admin/audit", {}, &why, query);

        if (!answer)
        {
            return fail(why);
        }

        const auto page = AuditPage::fromJson(*answer, &why); // untrusted text: nothing in it may drive the terminal

        if (!page)
        {
            return fail("the server's answer is not a record: " + why);
        }

        if (first)
        {
            sayRange(*page);
        }

        printPage(*page);

        if (!page->more || !m_p.isSet("after") || m_p.isSet("limit"))
        {
            return kOk;
        }

        query["after"] = std::to_string(page->next);
    }
}

void AuditVerb::printPage(const updraft::fleet::AuditPage& page) const
{
    if (m_p.isSet("json"))
    {
        printJson(page.toJson());
        return;
    }

    for (const auto& entry : page.entries)
    {
        printEntry(entry);
    }
}

void AuditVerb::printEntry(const updraft::fleet::AuditEntry& e)
{
    const std::string details = e.details();

    std::cout << e.id << "  " << e.ts << "  " << padded(e.outcome, 7) << "  " << e.title()
              << (e.subject.empty() ? "" : " " + e.subject) << (details.empty() ? "" : ": " + details) << "\n";
}

void AuditVerb::sayRange(const updraft::fleet::AuditPage& p) const
{
    std::int64_t after = 0;

    if (p.entries.empty() && p.first == 0)
    {
        std::cerr << "(nothing recorded yet)\n";
    }

    if (p.keptDays > 0)
    {
        std::cerr << "(entries older than " << updraft::fleet::Removed::days(p.keptDays) << " are removed)\n";
    }

    if (m_p.isSet("after") && updraft::base::Text::toInt64(m_p.value("after"), &after) && p.first > after + 1)
    {
        std::cerr << "(entries " << after + 1 << " to " << p.first - 1 << " are no longer on the server)\n";
    }
}
