#include "Braces.h"
#include "Formatter.h"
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
        } else if (what == "braces") {
            for (const auto &[path, text] : before) {
                for (const std::size_t line : conventions::Braces::missing(text)) {
                    std::cout << path << ":" << line << "\n";
                }
            }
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
