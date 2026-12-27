#pragma once
#include "Item.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace conventions {

// A file as it is going to be: the items it gets, and the files they come from.
struct Draft {
    std::vector<Item> items;
    std::vector<std::string> origins;
    std::set<std::string> forwards; // names that are declared, because their file can't be included
    bool isRebuilt = false;         // else `text` stays, but for the includes
    std::string text;

    void add(const std::string &origin, Item item)
    {
        if (origins.empty() || origins.back() != origin) {
            origins.push_back(origin);
        }
        items.push_back(std::move(item));
    }
};

using Drafts = std::map<std::string, Draft>;

} // namespace conventions
