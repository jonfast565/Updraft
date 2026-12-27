#pragma once
#include "updraft/accounts/AccessKey.h"

#include <set>
#include <string>
#include <vector>

// The pages of the sign-in for programs (OAuthDoor.h), the only ones this server has. They are plain HTML: no script, no picture, nothing from
// elsewhere, one style sheet inside, whose hash is in the policy. Every text from outside goes through text().
class OAuthPages
{
public:
    static std::string text(const std::string& s); // as HTML, also inside quotation marks
    static const std::string& policy();            // the Content-Security-Policy

    struct SignIn
    {
        std::string flow, client, company, problem;
        bool passwords = true;
    };

    static std::string signIn(const SignIn& p);
    static std::string code(const std::string& flow, const std::string& problem);

    struct Consent
    {
        std::string flow, name, host, backTo, account, role; // name: as the program says itself
        bool local = false;                                  // back to a program on the person's computer
        std::vector<updraft::accounts::KeyScope> offered;    // what the role can allow
        std::set<updraft::accounts::KeyScope> asked;
    };

    static std::string consent(const Consent& p);
    static std::string wait(const std::string& flow);
    // The program gets its answer. Not a redirect: browsers hold what a form leads to against `form-action`, every further redirect of the program too.
    static std::string back(const std::string& to, const std::string& name);
    // Nothing goes on from here. `back`: where the program hears of it, "" = nowhere.
    static std::string over(const std::string& heading, const std::string& why, const std::string& back,
                            const std::string& name);

private:
    static const std::string& style();
    static std::string page(const std::string& title, const std::string& body, const std::string& next = {});
    static std::string problem(const std::string& why);
    static std::string hidden(const std::string& flow);
};
