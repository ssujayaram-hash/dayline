#include "categorizer.hpp"

#include <utility>
#include <vector>

namespace dayline {

namespace {
std::map<std::string, Category>& customRulesStore() {
    static std::map<std::string, Category> rules;
    return rules;
}
} // namespace

void Categorizer::setCustomRules(const std::map<std::string, Category>& rules) {
    customRulesStore() = rules;
}

const std::map<std::string, Category>& Categorizer::getCustomRules() {
    return customRulesStore();
}

void Categorizer::addCustomRule(const std::string& appPattern, Category category) {
    std::string k = toLower(trim(appPattern));
    if (!k.empty()) {
        customRulesStore()[k] = category;
    }
}

bool Categorizer::removeCustomRule(const std::string& appPattern) {
    std::string k = toLower(trim(appPattern));
    return customRulesStore().erase(k) > 0;
}

Category Categorizer::categorize(const std::string& appName) {
    std::string k = toLower(trim(appName));

    // Custom rules take highest priority
    const auto& custom = customRulesStore();
    auto exactIt = custom.find(k);
    if (exactIt != custom.end()) return exactIt->second;
    for (const auto& kv : custom) {
        if (kv.first.size() >= 3 && k.find(kv.first) != std::string::npos) {
            return kv.second;
        }
    }

    static const std::vector<std::pair<const char*, Category>> rules = {
        // Productivity
        {"notion", Category::Productivity},
        {"obsidian", Category::Productivity},
        {"calendar", Category::Productivity},
        {"google calendar", Category::Productivity},
        {"notes", Category::Productivity},
        {"keep", Category::Productivity},
        {"todoist", Category::Productivity},
        {"ticktick", Category::Productivity},
        {"docs", Category::Productivity},
        {"sheets", Category::Productivity},
        {"slides", Category::Productivity},
        {"drive", Category::Productivity},
        {"dropbox", Category::Productivity},
        {"vs code", Category::Productivity},
        {"vscode", Category::Productivity},
        {"github", Category::Productivity},
        {"slack", Category::Productivity},
        {"teams", Category::Productivity},
        {"jira", Category::Productivity},
        {"linear", Category::Productivity},
        {"anki", Category::Productivity},
        {"duolingo", Category::Productivity},
        {"kindle", Category::Productivity},
        {"reader", Category::Productivity},
        {"chatgpt", Category::Productivity},
        {"gemini", Category::Productivity},
        {"claude", Category::Productivity},
        {"terminal", Category::Productivity},
        {"focus", Category::Productivity},
        {"forest", Category::Productivity},
        {"pdf", Category::Productivity},

        // Communication
        {"whatsapp", Category::Communication},
        {"telegram", Category::Communication},
        {"signal", Category::Communication},
        {"messages", Category::Communication},
        {"sms", Category::Communication},
        {"phone", Category::Communication},
        {"call", Category::Communication},
        {"gmail", Category::Communication},
        {"outlook", Category::Communication},
        {"mail", Category::Communication},
        {"discord", Category::Communication},
        {"zoom", Category::Communication},
        {"meet", Category::Communication},
        {"facetime", Category::Communication},

        // Social
        {"instagram", Category::Social},
        {"tiktok", Category::Social},
        {"reddit", Category::Social},
        {"twitter", Category::Social},
        {"x", Category::Social},
        {"facebook", Category::Social},
        {"snapchat", Category::Social},
        {"threads", Category::Social},
        {"linkedin", Category::Social},
        {"pinterest", Category::Social},
        {"bereal", Category::Social},

        // Media
        {"youtube", Category::Media},
        {"netflix", Category::Media},
        {"spotify", Category::Media},
        {"apple music", Category::Media},
        {"twitch", Category::Media},
        {"podcast", Category::Media},
        {"prime video", Category::Media},
        {"disney", Category::Media},
        {"hulu", Category::Media},
        {"audible", Category::Media},
        {"camera", Category::Media},
        {"photos", Category::Media},
        {"gallery", Category::Media},
        {"game", Category::Media},
        {"chess", Category::Media},

        // Health
        {"health", Category::Health},
        {"strava", Category::Health},
        {"fitbit", Category::Health},
        {"garmin", Category::Health},
        {"myfitnesspal", Category::Health},
        {"headspace", Category::Health},
        {"calm", Category::Health},
        {"sleep", Category::Health},
        {"workout", Category::Health},
        {"meditat", Category::Health},
        {"steps", Category::Health},

        // Finance
        {"bank", Category::Finance},
        {"paytm", Category::Finance},
        {"gpay", Category::Finance},
        {"google pay", Category::Finance},
        {"phonepe", Category::Finance},
        {"venmo", Category::Finance},
        {"paypal", Category::Finance},
        {"robinhood", Category::Finance},
        {"zerodha", Category::Finance},
        {"wallet", Category::Finance},
        {"splitwise", Category::Finance},
        {"ynab", Category::Finance},

        // Utilities
        {"maps", Category::Utilities},
        {"google maps", Category::Utilities},
        {"uber", Category::Utilities},
        {"lyft", Category::Utilities},
        {"weather", Category::Utilities},
        {"clock", Category::Utilities},
        {"alarm", Category::Utilities},
        {"timer", Category::Utilities},
        {"calculator", Category::Utilities},
        {"settings", Category::Utilities},
        {"chrome", Category::Utilities},
        {"safari", Category::Utilities},
        {"firefox", Category::Utilities},
        {"browser", Category::Utilities},
        {"files", Category::Utilities},
        {"amazon", Category::Utilities},
    };

    // Exact match first (important for short names like "x")
    for (const auto& rule : rules) {
        if (k == rule.first) return rule.second;
    }
    // Substring match for longer tokens
    for (const auto& rule : rules) {
        if (std::string(rule.first).size() >= 3 && k.find(rule.first) != std::string::npos) {
            return rule.second;
        }
    }
    return Category::Other;
}

bool Categorizer::isProductive(Category c) {
    return c == Category::Productivity || c == Category::Health;
}

bool Categorizer::isDistracting(Category c) {
    return c == Category::Social || c == Category::Media;
}

} // namespace dayline
