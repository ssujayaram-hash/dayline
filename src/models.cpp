#include "models.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <sstream>
#include <iomanip>

namespace dayline {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string toLower(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string categoryToString(Category c) {
    switch (c) {
        case Category::Productivity:  return "Productivity";
        case Category::Communication: return "Communication";
        case Category::Social:        return "Social";
        case Category::Media:         return "Media";
        case Category::Health:        return "Health";
        case Category::Finance:       return "Finance";
        case Category::Utilities:     return "Utilities";
        case Category::Other:         return "Other";
    }
    return "Other";
}

Category categoryFromString(const std::string& s) {
    std::string k = toLower(trim(s));
    if (k == "productivity" || k == "work" || k == "study") return Category::Productivity;
    if (k == "communication" || k == "messaging" || k == "chat" || k == "calls") return Category::Communication;
    if (k == "social" || k == "social media") return Category::Social;
    if (k == "media" || k == "video" || k == "music" || k == "entertainment") return Category::Media;
    if (k == "health" || k == "fitness" || k == "wellness") return Category::Health;
    if (k == "finance" || k == "banking" || k == "money") return Category::Finance;
    if (k == "utilities" || k == "tools" || k == "system" || k == "maps") return Category::Utilities;
    return Category::Other;
}

std::string categoryShortTag(Category c) {
    switch (c) {
        case Category::Productivity:  return "PROD";
        case Category::Communication: return "COMM";
        case Category::Social:        return "SOC ";
        case Category::Media:         return "MED ";
        case Category::Health:        return "HLTH";
        case Category::Finance:       return "FIN ";
        case Category::Utilities:     return "UTIL";
        case Category::Other:         return "OTHR";
    }
    return "OTHR";
}

bool isValidDate(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (size_t i = 0; i < date.size(); ++i) {
        if (i == 4 || i == 7) continue;
        if (!std::isdigit(static_cast<unsigned char>(date[i]))) return false;
    }
    int m = std::stoi(date.substr(5, 2));
    int d = std::stoi(date.substr(8, 2));
    return m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

bool isValidTime(const std::string& hhmm) {
    if (hhmm.size() != 5 || hhmm[2] != ':') return false;
    if (!std::isdigit(static_cast<unsigned char>(hhmm[0])) ||
        !std::isdigit(static_cast<unsigned char>(hhmm[1])) ||
        !std::isdigit(static_cast<unsigned char>(hhmm[3])) ||
        !std::isdigit(static_cast<unsigned char>(hhmm[4]))) return false;
    int h = std::stoi(hhmm.substr(0, 2));
    int m = std::stoi(hhmm.substr(3, 2));
    return h >= 0 && h <= 23 && m >= 0 && m <= 59;
}

int ActivityEvent::startMinuteOfDay() const {
    if (!isValidTime(startTime)) return 0;
    return std::stoi(startTime.substr(0, 2)) * 60 + std::stoi(startTime.substr(3, 2));
}

int ActivityEvent::endMinuteOfDay() const {
    return startMinuteOfDay() + std::max(1, durationMin);
}

std::string ActivityEvent::endTime() const {
    int total = endMinuteOfDay() % (24 * 60);
    int h = total / 60;
    int m = total % 60;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", h, m);
    return std::string(buf);
}

std::string ActivityEvent::computeKey() const {
    std::ostringstream oss;
    oss << date << "|" << startTime << "|" << toLower(trim(appName)) << "|" << durationMin;
    return oss.str();
}

std::string todayDate() {
    std::time_t now = std::time(nullptr);
    std::tm localTm{};
#ifdef _WIN32
    localtime_s(&localTm, &now);
#else
    localtime_r(&now, &localTm);
#endif
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday);
    return std::string(buf);
}

std::string shiftDate(const std::string& date, int deltaDays) {
    if (!isValidDate(date)) return todayDate();
    std::tm tmVal{};
    tmVal.tm_year = std::stoi(date.substr(0, 4)) - 1900;
    tmVal.tm_mon  = std::stoi(date.substr(5, 2)) - 1;
    tmVal.tm_mday = std::stoi(date.substr(8, 2)) + deltaDays;
    tmVal.tm_hour = 12;
    std::mktime(&tmVal);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  tmVal.tm_year + 1900, tmVal.tm_mon + 1, tmVal.tm_mday);
    return std::string(buf);
}

std::string formatDuration(int minutes) {
    if (minutes <= 0) return "0m";
    int h = minutes / 60;
    int m = minutes % 60;
    if (h == 0) return std::to_string(m) + "m";
    if (m == 0) return std::to_string(h) + "h";
    return std::to_string(h) + "h " + std::to_string(m) + "m";
}

std::string formatHour(int hour) {
    hour = ((hour % 24) + 24) % 24;
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d:00", hour);
    return std::string(buf);
}

} // namespace dayline
