#include "OAuthPages.h"

#include "updraft/accounts/KeyScopes.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"
#include "Word.h"

#include <algorithm>

using updraft::accounts::KeyScope;
using updraft::accounts::KeyScopes;
using updraft::base::Crypto;

namespace
{

constexpr Word kWords[] =
{
    {
        KeyScope::Read,
        "See the fleet",
        "Machines, compliance, alerts, versions. Always on.",
        false
    },
    {
        KeyScope::Private,
        "Read script texts and output",
        "Also install logs, the server's record and hardware addresses.",
        false
    },
    {
        KeyScope::Change,
        "Change what needs no approval",
        "Rules, tags, alerts, drafts of commands. It can also forget a machine for good.",
        false
    },
    {
        KeyScope::Sign,
        "Have the server approve",
        "Versions, settings, assigned software. This reaches every machine without another question.",
        true
    }
};

}

std::string OAuthPages::text(const std::string& s)
{
    std::string out;

    for (const char c : s)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&#39;";
            break;
        default:
            out += c;
        }
    }

    return out;
}

const std::string& OAuthPages::style()
{
    static const std::string css =
        R"(:root{color-scheme:light dark;--bg:#f3f4f6;--pane:#fff;--ink:#111827;--dim:#4b5563;--line:#9ca3af;--accent:#1d4ed8;--on:#fff;--warn:#b45309;--bad:#b91c1c}
@media(prefers-color-scheme:dark){:root{--bg:#111418;--pane:#1b1f24;--ink:#e5e7eb;--dim:#a8b0bb;--line:#6b7280;--accent:#60a5fa;--on:#0b1220;--warn:#fbbf24;--bad:#f87171}}
*{box-sizing:border-box}
body{margin:0;padding:24px 12px;background:var(--bg);color:var(--ink);font:15px/1.45 system-ui,sans-serif}
main{max-width:440px;margin:0 auto;padding:20px;background:var(--pane);border:1px solid var(--line)}
h1{margin:0 0 12px;font-size:19px;overflow-wrap:anywhere}
p{margin:0 0 12px}
label{display:block;margin:0 0 12px}
label span{display:block;margin-bottom:4px}
input[type=text],input[type=password]{width:100%;padding:7px 8px;font:inherit;color:var(--ink);background:var(--pane);border:1px solid var(--line);border-radius:0}
button,.button{display:inline-block;margin:4px 8px 0 0;padding:7px 16px;font:inherit;color:var(--ink);background:var(--pane);border:1px solid var(--line);border-radius:0;text-decoration:none;cursor:pointer}
.main{color:var(--on);background:var(--accent);border-color:var(--accent)}
:focus-visible{outline:2px solid var(--accent);outline-offset:2px}
a{color:var(--accent)}
dl{display:grid;grid-template-columns:max-content 1fr;gap:4px 14px;margin:0 0 14px}
dt{color:var(--dim)}
dd{margin:0;overflow-wrap:anywhere}
fieldset{margin:0 0 12px;padding:8px 12px 4px;border:1px solid var(--line)}
.tick{display:grid;grid-template-columns:20px 1fr;gap:0 6px;margin:6px 0}
.tick input{margin:4px 0 0;align-self:start}
.tick b{font-weight:600}
small{display:block;color:var(--dim);font-size:13px}
.warn{color:var(--warn)}
.note{padding:8px 10px;border-left:3px solid var(--warn)}
.bad{padding:8px 10px;border-left:3px solid var(--bad);color:var(--bad)}
hr{margin:16px 0;border:0;border-top:1px solid var(--line)})";

    return css;
}

const std::string& OAuthPages::policy()
{
    static const std::string all = "default-src 'none'; style-src 'sha256-" +
                                   Crypto::toBase64(Crypto::sha256(style())) +
                                   "'; base-uri 'none'; frame-ancestors 'none'; form-action 'self'";

    return all;
}

std::string OAuthPages::page(const std::string& title, const std::string& body, const std::string& next)
{
    return "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">" +
           (next.empty() ? std::string() : "<meta http-equiv=\"refresh\" content=\"0;url=" + text(next) + "\">") +
           "<title>" + text(title) + " - Updraft Fleet</title><style>" + style() + "</style></head><body><main><h1>" +
           text(title) + "</h1>" + body + "</main></body></html>\n";
}

std::string OAuthPages::problem(const std::string& why)
{
    return why.empty() ? std::string() : "<p class=\"bad\" role=\"alert\">" + text(why) + "</p>";
}

std::string OAuthPages::hidden(const std::string& flow)
{
    return "<input type=\"hidden\" name=\"flow\" value=\"" + text(flow) + "\">";
}

std::string OAuthPages::signIn(const SignIn& p)
{
    std::string currentText =
        "<p>The program at <b>" + text(p.client) + "</b> wants to use this fleet server.</p>" + problem(p.problem);
    const std::string company = p.company.empty() ? std::string()
                                                  : "<p><a class=\"button" + std::string(p.passwords ? "" : " main") +
                                                        "\" href=\"/oauth/company/start?flow=" + text(p.flow) +
                                                        "\">Sign in with " + text(p.company) + "</a></p>";

    if (!p.passwords)
    {
        currentText += company + "<hr>";
    }

    currentText +=
        "<form method=\"post\" action=\"/oauth/sign-in\">" + hidden(p.flow) +
        "<label><span>User name</span><input type=\"text\" name=\"user\" autocomplete=\"username\" autocapitalize=\"none\" spellcheck=\"false\" required" +
        (p.passwords ? " autofocus" : "") +
        "></label>"
        "<label><span>Password</span><input type=\"password\" name=\"password\" autocomplete=\"current-password\" required></label>"
        "<button" +
        (p.passwords ? " class=\"main\"" : "") + " type=\"submit\">Sign in</button></form>";

    if (!p.passwords)
    {
        currentText += "<p><small>Passwords work for admins only.</small></p>";
    }
    else if (!company.empty())
    {
        currentText += "<hr>" + company;
    }

    return page("Sign in", currentText);
}

std::string OAuthPages::code(const std::string& flow, const std::string& why)
{
    return page(
        "Second factor",
        problem(why) + "<form method=\"post\" action=\"/oauth/code\">" + hidden(flow) +
            "<label><span>Code from your authenticator app, or a recovery code</span><input type=\"text\" name=\"code\" autocomplete=\"one-time-code\" spellcheck=\"false\" required autofocus></label>"
            "<button class=\"main\" type=\"submit\">Continue</button></form>");
}

std::string OAuthPages::consent(const Consent& p)
{
    std::string currentText = "<dl><dt>Calls itself</dt><dd>" + text(p.name) + "</dd><dt>Comes from</dt><dd><b>" +
                              text(p.host) + "</b></dd><dt>Goes back to</dt><dd><b>" + text(p.backTo) + "</b>" +
                              (p.local ? " (this computer)" : "") + "</dd><dt>Acts as</dt><dd>" + text(p.account) +
                              " (" + text(p.role) + ")</dd></dl>";

    if (p.local)
    {
        currentText +=
            "<p class=\"note\">Any program on this computer can say it is this one. Allow it only if you just started this yourself.</p>";
    }

    currentText +=
        "<form method=\"post\" action=\"/oauth/consent\">" + hidden(p.flow) + "<fieldset><legend>It may</legend>";

    for (const Word& w : kWords)
    {
        if (std::ranges::find(p.offered, w.scope) == p.offered.end())
        {
            continue;
        }

        const std::string name = KeyScopes::name(w.scope);
        const bool always = w.scope == KeyScope::Read;

        currentText += "<label class=\"tick\"><input type=\"checkbox\"" +
                       (always ? std::string(" checked disabled") : " name=\"may_" + name + "\" value=\"on\"") +
                       "><span><b>" + w.label + "</b>" + (!always && p.asked.contains(w.scope) ? " (asked for)" : "") +
                       "<small" + (w.warns ? " class=\"warn\"" : "") + ">" + (w.warns ? "Careful: " : "") + w.hint +
                       "</small></span></label>";
    }

    currentText +=
        "</fieldset><p><small>You can end this in the console under Keys, Access keys.</small></p>"
        "<button class=\"main\" type=\"submit\" name=\"decision\" value=\"allow\">Allow</button><button type=\"submit\" name=\"decision\" value=\"deny\">Don't allow</button></form>";
    return page("Connect " + p.name + "?", currentText);
}

std::string OAuthPages::wait(const std::string& flow)
{
    return page("One moment",
                "<p>The last step is not done yet.</p><p><a class=\"button main\" href=\"/oauth/step?flow=" +
                    text(flow) + "\">Continue</a></p>");
}

std::string OAuthPages::back(const std::string& to, const std::string& name)
{
    return page("Back to " + name,
                "<p>Your browser goes there by itself.</p><p><a class=\"button main\" href=\"" + text(to) +
                    "\">Continue</a></p>",
                to);
}

std::string OAuthPages::over(const std::string& heading, const std::string& why, const std::string& back,
                             const std::string& name)
{
    return page(heading, "<p role=\"alert\">" + text(why) + "</p>" +
                             (back.empty() ? "<p>You can close this page.</p>"
                                           : "<p><a class=\"button main\" href=\"" + text(back) + "\">Back to " +
                                                 text(name) + "</a></p>"));
}
