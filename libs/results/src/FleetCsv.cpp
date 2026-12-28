#include "updraft/results/FleetCsv.h"

#include "updraft/results/PlainText.h"
#include "updraft/results/ResultFile.h"

namespace updraft::results
{

using base::Json;

std::string FleetCsv::line(const std::vector<std::string>& fields)
{
    std::string out;

    for (const std::string& f : fields)
    {
        out += (out.empty() ? "" : ",") + ResultFile::csvField(PlainText::clean(f));
    }

    return out + "\r\n";
}

std::string FleetCsv::joined(const Json& list)
{
    std::string out;

    for (const Json& v : list.array())
    {
        out += (out.empty() ? "" : ", ") + v.asString();
    }

    return out;
}

std::string FleetCsv::machines(const Json& list)
{
    std::string out =
        "machine,label,hostname,presence,last_seen,platform,agent,host_groups,tags,note,software,pass,fail,unknown,excepted\r\n";

    for (const Json& m : list.array())
    {
        std::string software;

        for (const Json& p : m["products"].array())
        {
            const std::string& installed = p["installed"].asString();

            software += (software.empty() ? "" : ", ") + p["product"].asString() +
                        (installed.empty() ? " (not installed)" : " " + installed);
        }

        const Json& compliance = m["compliance"];

        const auto count = [&compliance](const char* of)
        {
            return std::to_string(compliance[of].asInt());
        };

        out += line(
        {
            m["id"].asString(), m["label"].asString(), m["hostname"].asString(), m["presence"].asString(),
            m["last_seen"].asString(), m["platform"].asString(), m["agent"].asString(), joined(m["host_groups"]),
            joined(m["tags"]), m["note"].asString(), software, count("pass"), count("fail"), count("unknown"),
            count("excepted")
        });
    }

    return out;
}

std::string FleetCsv::compliance(const Json& rules)
{
    std::string out = "rule,title,pass,fail,unknown,excepted,result,machine,label,evidence,until,reason\r\n";

    for (const Json& r : rules.array())
    {
        const auto add = [&](const char* result, const Json& m)
        {
            out += line(
            {
                r["id"].asString(), r["title"].asString(), std::to_string(r["pass"].asInt()),
                std::to_string(r["fail"].asInt()), std::to_string(r["unknown"].asInt()),
                std::to_string(r["excepted"].asInt()), result, m["machine"].asString(), m["label"].asString(),
                m["evidence"].asString(), m["until"].asString(), m["reason"].asString()
            });
        };

        for (const Json& m : r["failing"].array())
        {
            add("Fail", m);
        }

        for (const Json& m : r["excepted_machines"].array())
        {
            add("Excepted", m);
        }

        if (r["failing"].size() + r["excepted_machines"].size() == 0)
        {
            add("", Json());
        }
    }

    return out;
}

std::string FleetCsv::changes(const Json& list)
{
    std::string out = "at,machine,name,item,before,after\r\n";

    for (const Json& c : list.array())
    {
        out += line(
        {
            c["at"].asString(), c["machine"].asString(), c["name"].asString(), c["item"].asString(),
            c["before"].asString(), c["after"].asString()
        });
    }

    return out;
}

} // namespace updraft::results
