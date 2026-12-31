// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyEdit.h                                                                        |
// | Description: One policy edit: read the current document (verified when asked), apply the action, |
// |              sign, write or push.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyEditor.h"

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>

using namespace updraft;

// One policy edit: read the current document (verified when asked), apply the action, sign, write or push.
class PolicyEdit
{
public:
    static std::optional<std::string> read(const std::string& path) { return base::Fs::readFile(path, kMaxDocument); }

    static std::optional<std::string> secretKey(const base::CommandLine& p);

private:
    static constexpr std::size_t kMaxDocument = 64 * 1024 * 1024;

    static bool exists(const std::string& path)
    {
        std::error_code ec;

        return std::filesystem::exists(base::Fs::path(path), ec);
    }

public:
    explicit PolicyEdit(const base::CommandLine& p)
        : m_p(p),
          m_byServer(p.isSet("server")),
          m_remote(!p.isSet("file")),
          m_path(p.isSet("path") ? p.value("path") : "channels.json"),
          m_channel(p.isSet("channel") ? p.value("channel") : "stable"),
          m_ref(p.isSet("ref") ? p.value("ref") : "main"),
          m_action(p.positional()[0]),
          m_args(p.positional().begin() + 1, p.positional().end())
    {}

    int run();

private:
    using PolicyChanges = publish::PolicyChanges;
    using Handler = std::function<std::string(const PolicyEdit&, PolicyChanges*)>;

    base::Result<std::string> current() const;

    TrustOption::Fetch published() const;

    std::string signature() const;

    // Why the policy that is there can't be worked with, or "".
    std::string problemOf(const std::string& policy) const;

    // Has the server approve the changes; `back`: the versions that machines go back to.
    int saveOnServer(const std::string& policy, const std::vector<std::string>& back, PolicyChanges* changes);

    static base::Json listOf(const std::string& text); // of what is between the commas

    // Before widening a rollout, look at how it is going. This only warns: the publisher decides.
    void warnFromFleet() const;

    std::string need(std::size_t n) const
    {
        return m_args.size() < n ? "not enough arguments for '" + m_action + "'" : std::string();
    }

    std::string needOption(std::size_t n, const char* option) const
    {
        if (std::string text = need(n); !text.empty())
        {
            return text;
        }

        return m_p.isSet(option) ? std::string() : m_action + " needs --" + option;
    }

    int number(const char* option) const { return std::atoi(m_p.value(option).c_str()); }

    static std::string add(PolicyChanges* c, const std::string& missing, base::Json change)
    {
        if (missing.empty())
        {
            c->add(std::move(change));
        }

        return missing;
    }

    base::Json change(const char* name) const
    {
        return base::Json().set("do", name).set("product", m_args.empty() ? std::string() : m_args[0]);
    }

    std::string arg(std::size_t n) const { return n < m_args.size() ? m_args[n] : std::string(); }

    std::string promote(PolicyChanges* c) const;

    std::string schedule(PolicyChanges* changes) const;

    std::string expire(PolicyChanges* c) const;

    static const std::map<std::string, Handler>& handlers();

    // A policy signed here takes machines back by itself. The person's word goes in so that it holds when a fleet
    // server signs the policy again.
    void keepBack(const std::vector<std::string>& to, publish::PolicyEditor* editor) const;

    // The key signs without being asked for; the versions come from the server, so a person looks at those. "" or why
    // machines stay.
    std::string letBack(const std::vector<std::string>& to, const std::string& said, PolicyChanges* changes);

    std::string stays(const std::vector<std::string>& all, const std::string& why) const;

    std::string stepBack(PolicyChanges* c) const;

    static std::string until(const publish::PolicyEditor::Signed& s)
    {
        return s.expires.empty() ? std::string() : ", valid until " + s.expires;
    }

    // The server signs what it makes of these changes itself, if whoever is signed in may ask for it.
    int ask(const std::string& madeFor, const PolicyChanges& changes) const;

    int save(publish::PolicyEditor& editor) const;

    const base::CommandLine& m_p;
    bool m_byServer;
    bool m_remote;
    std::string m_path;
    std::string m_channel;
    std::string m_ref;
    std::string m_action;
    std::optional<Trust> m_trust;
    bool m_there = false;
    std::vector<std::string> m_args;
};
