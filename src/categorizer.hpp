#pragma once

#include "models.hpp"
#include <map>
#include <string>

namespace dayline {

class Categorizer {
public:
    static Category categorize(const std::string& appName);
    static bool isProductive(Category c);
    static bool isDistracting(Category c);

    // Custom user-defined app -> category rules (persisted in data/category_rules.csv)
    static void setCustomRules(const std::map<std::string, Category>& rules);
    static const std::map<std::string, Category>& getCustomRules();
    static void addCustomRule(const std::string& appPattern, Category category);
    static bool removeCustomRule(const std::string& appPattern);
};

} // namespace dayline
