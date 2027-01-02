// +--------------------------------------------------------------------------------------------------+
// | File:        EntryCheck.h                                                                        |
// | Description: The rules for one entry, field by field.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/VmSpec.h"

namespace updraft::fleet
{

// The rules for one entry, field by field.
class EntryCheck
{
public:
    // "a, b or c"
    static std::string choices(const std::vector<std::string>& all);

public:
    explicit EntryCheck(const VmEntry& e)
        : m_e(e)
    {}

    FieldProblems run();

private:
    void need(bool ok, const char* field, const std::string& text)
    {
        if (!ok)
        {
            m_out.push_back({ field, text });
        }
    }

    void create();

    void otherName()
    {
        need(Vms::validOtherName(m_e.fromVm), "from_vm",
             "must be the name of a VM on the host, one line of up to 200 characters");
    }

    void copy()
    {
        need(Vms::validName(m_e.copyOf), "copy_of", "must be the name of a VM the agent made");
        need(m_e.copyOf != m_e.name, "copy_of", "is the new VM itself");
        need(m_e.templateName.empty() && !m_e.spec, "copy_of", "cannot go with a template or a spec");
    }

    void spec(const VmSpec& s);

    void size(const char* field, int n, FieldRange range, FieldRange usual)
    {
        need(range.holds(n), field,
             "must be " + range.text() + (range.least > usual.least ? ": windows needs that much" : ""));
    }

    void boot();

    const VmEntry& m_e;
    FieldProblems m_out;
};

} // namespace updraft::fleet
