#include "Braces.h"
#include "Formatter.h"
#include "Guards.h"
#include "IncludeFixer.h"
#include "Settings.h"
#include "SourceLists.h"
#include "Splitter.h"
#include "Survey.h"

#include <iostream>

int main(int argc, char **argv)
{
    const std::string what = argc > 1 ? argv[1] : "";
    const std::filesystem::path root = argc > 2 ? argv[2] : ".";
    try {
        const conventions::Project::Texts before = conventions::Project::load(root);
        if (what == "survey") {
            conventions::Survey::print(conventions::Project(before));
        } else if (what == "split") {
            const conventions::Settings settings = conventions::Settings::load(root / "tools/conventions/conventions.json");
            const conventions::Project project(before);
            const conventions::Splitter splitter(project, settings);
            for (const std::string &problem : splitter.problems()) {
                std::cout << problem << "\n";
            }
            if (!splitter.problems().empty()) {
                return 1;
            }
            const conventions::IncludeFixer includes(project, splitter.drafts());
            for (const std::string &problem : includes.problems()) {
                std::cout << problem << "\n";
            }
            const conventions::Formatter formatter(root / ".clang-format");
            conventions::Project::save(root, before, formatter.format(includes.texts()));
            conventions::SourceLists(root, splitter.drafts()).rewrite();
        } else if (what == "braces") {
            for (const auto &[path, text] : before) {
                for (const std::size_t line : conventions::Braces::missing(text)) {
                    std::cout << path << ":" << line << "\n";
                }
            }
        } else if (what == "guards") {
            const conventions::Formatter formatter(root / ".clang-format");
            conventions::Project::Texts after = before;
            for (auto &[path, text] : after) {
                text = conventions::Guards::first(text);
            }
            conventions::Project::save(root, before, formatter.format(after));
        } else if (what == "format") {
            const conventions::Formatter formatter(root / ".clang-format");
            conventions::Project::save(root, before, formatter.format(before));
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return 0;
}
