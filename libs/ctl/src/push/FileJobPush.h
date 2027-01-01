// +--------------------------------------------------------------------------------------------------+
// | File:        FileJobPush.h                                                                       |
// | Description: --action file-job: one operation with files on each of the machines.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/FileJob.h"

#include <string>
#include <vector>

// --action file-job: one operation with files on each of the machines. What is sent goes to the fleet server's shelf
// first, locked on this computer.
class FileJobPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;
    std::string bring() override;
    void takeBack() override;

    bool sealed() const override { return true; }

    bool hasOutput() const override { return false; }

    void sayNext(const std::string& id, const Frame& frame, std::ostream& say) const override;

private:
    struct Way
    {
        const char* option;
        updraft::files::Operation::Kind kind;
        bool takesTo;
    };

    static const std::vector<Way>& ways();

    bool sends() const { return m_job.op.kind == updraft::files::Operation::Kind::Send; }

    updraft::fleet::FileJob m_job;
    std::vector<std::string> m_mine; // files of this computer
    bool m_brought = false;
};
