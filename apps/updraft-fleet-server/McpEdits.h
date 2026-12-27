// +--------------------------------------------------------------------------------------------------+
// | File:        McpEdits.h                                                                          |
// | Description: The tools that are more than one request.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "McpTools.h"

// The tools that are more than one request. Where an endpoint takes a whole list, a tool changes one entry of it: the
// list is read, checked against the revision the caller saw, and sent back. All of that happens under the server's
// lock, so nothing comes between.
class McpEdits
{
public:
    using Json = McpTools::Json;
    using Outcome = McpTools::Outcome;
    using Work = McpTools::Work;

    static Outcome listRules(const Json& a, const Work& w);
    static Outcome setRule(const Json& a, const Work& w);
    static Outcome removeRule(const Json& a, const Work& w);
    static Outcome setCategory(const Json& a, const Work& w);
    static Outcome removeCategory(const Json& a, const Work& w);
    static Outcome setSmartGroup(const Json& a, const Work& w);
    static Outcome removeSmartGroup(const Json& a, const Work& w);
    static Outcome setAlertLimits(const Json& a, const Work& w);
    static Outcome policy(const Json& a, const Work& w);
    static Outcome catalog(const Json& a, const Work& w);
    static Outcome changePolicy(const Json& a, const Work& w);
    static Outcome changeCatalog(const Json& a, const Work& w);

    template <class A>
    static Outcome draftOf(const Json& a, const Work& w)
    {
        return draft(A::kName, a, w);
    } // A names the action

    template <class A>
    static Outcome runOf(const Json& a, const Work& w)
    {
        return runNow(A::kName, a, w);
    }

    static Outcome control(const Json& a, const Work& w);
    static Outcome changeSettings(const Json& a, const Work& w);
    static Outcome ruleLanguage(const Json& a, const Work& w);
    static Outcome settingsReference(const Json& a, const Work& w);

private:
    static Json proposal(const std::string& action, const Json& a); // {"command", "reason", "valid_minutes"?}
    static Outcome draft(const std::string& action, const Json& a, const Work& w);
    static Outcome runNow(const std::string& action, const Json& a, const Work& w);
    static Outcome send(const Json& sent, const Work& w);

    struct Kind
    {
        const char* path;
        const char* member;
    }; // where the list is, and its name there

    static const Kind kRules;
    static const Kind kCategories;
    static const Kind kGroups;
    static std::string revisionOf(const Kind& k, const Json& read);
    using Edit = std::function<std::string(Json::Array*)>; // "" or why not
    static Outcome change(const Kind& k, const Json& a, const Work& w, const Edit& edit);
    static Outcome put(const Kind& k, const Json& a, const Work& w, const Json& entry);
    static Outcome remove(const Kind& k, const Json& a, const Work& w);
    static Outcome sign(const char* path, const Json& a, const Work& w);
    static Outcome published(const char* file, const char* member, const Work& w);
};
