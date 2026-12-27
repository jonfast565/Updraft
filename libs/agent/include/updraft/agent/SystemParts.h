#pragma once
// Services and files, as SystemKeeper reads and changes them.

#include "updraft/agent/Export.h"
#include "updraft/agent/SystemRecordFile.h"
#include "updraft/manage/Machine.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// This machine's services by the names people use for them. What was read is kept until something was changed: a list takes seconds.
class UPDRAFT_AGENT_EXPORT SystemServices
{
public:
    explicit SystemServices(std::unique_ptr<manage::Machine> machine)
        : m_machine(std::move(machine))
    {}

    struct Found
    {
        std::string trouble;
        std::optional<manage::Service> service;
    }; // trouble: they can't be read

    Found find(const std::string& name);
    std::string act(manage::ServiceOp op, const std::string& name); // "" or why not
    // It is up or not, and starts with the system or not; what is that way already is left alone.
    std::string bring(const std::string& name, bool up, manage::AtStart start);
    std::string forbid(const std::string& name); // as manage::Service::forbidden

    static bool up(const manage::Service& s)
    {
        return s.state == manage::ServiceState::Running || s.state == manage::ServiceState::Finished;
    }

private:
    std::unique_ptr<manage::Machine> m_machine;
    std::optional<manage::Machine::Found<manage::Service>> m_all;
};

class UPDRAFT_AGENT_EXPORT ServicePart : public SystemPart
{
public:
    explicit ServicePart(std::shared_ptr<SystemServices> services)
        : m_services(std::move(services))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    std::shared_ptr<SystemServices> m_services;
};

class UPDRAFT_AGENT_EXPORT FilePart : public SystemPart
{
public:
    static constexpr std::int64_t kMost = 1 << 20; // of a file that would be replaced: it has to be put away first

    // `store`: where files from before are kept, for the agent alone. `own`: files and folders of Updraft's, which stay as they are.
    FilePart(std::string store, std::vector<std::string> own, std::shared_ptr<SystemServices> services)
        : m_store(std::move(store)),
          m_own(std::move(own)),
          m_services(std::move(services))
    {}

    Seen look(const SystemItem& item) override;
    Done keep(const SystemItem& item, const base::Json& now) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

    bool same(const base::Json& a, const base::Json& b) const override
    {
        return a["sha256"] == b["sha256"];
    } // who may read it is not what it says

    void tidy(const std::vector<base::Json>& kept) override;

private:
    bool updrafts(const std::string& path) const;
    std::string restart(const std::string& service);
    std::string putBack(const std::string& path, const base::Json& before);
    std::string m_store;
    std::vector<std::string> m_own;
    std::shared_ptr<SystemServices> m_services;
};

} // namespace updraft::agent
