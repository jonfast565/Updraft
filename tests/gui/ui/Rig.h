// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: An agent service with its message window logic, for sending messages to whoever     |
// |              sits at the machine.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/GuiTestNetwork.h"
#include "MessagesUiSink.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/agent/AgentService.h"
#include "updraft/agent/MessageKeeper.h"
#include "updraft/ui/MessageController.h"

#include <QApplication>

using namespace updraft;

struct Rig
{
    test::TempDir dir;
    std::optional<agent::AgentConfig> config;
    std::unique_ptr<test::TestNetwork> net;
    std::unique_ptr<agent::AgentService> service;
    std::unique_ptr<QSettings> settings;
    MessagesUiSink sink;
    std::unique_ptr<notify::Notifier> notifier;
    std::unique_ptr<ui::MessageController> messages;

    Rig();

    agent::MessageKeeper& keeper() { return *service->engine().messages(); }

    void send(const std::string& id, const std::string& title, const std::string& text, bool urgent = false,
              std::chrono::minutes lasts = std::chrono::minutes(60))
    {
        UPDRAFT_COMPARE(keeper().add(id, "Alex", { title, text, urgent }, base::Time::now() + lasts), std::string());
    }

    std::size_t waiting() { return keeper().view().size(); }
};
