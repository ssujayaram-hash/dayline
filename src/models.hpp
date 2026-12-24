#pragma once

#include <string>
#include <vector>
#include <map>
#include <cstdint>

namespace dayline {

enum class Category {
    Productivity,
    Communication,
    Social,
    Media,
    Health,
    Finance,
    Utilities,
    Other
};

std::string categoryToString(Category c);
Category categoryFromString(const std::string& s);
std::string categoryShortTag(Category c);

struct ActivityEvent {
    std::string id;          // Deterministic key for deduplication
    std::string date;        // YYYY-MM-DD
    std::string startTime;   // HH:MM (24h)
    int durationMin = 0;     // Duration in minutes (>= 1)
    std::string appName;     // e.g., "WhatsApp", "VS Code", "Instagram"
    Category category = Category::Other;
    bool isPickup = true;    // Whether session began with a screen unlock/pickup
    std::string note;        // Optional auto/user context note

    int startMinuteOfDay() const;
    int endMinuteOfDay() const;
    std::string endTime() const;
    std::string computeKey() const;
};

struct JournalNote {
    std::string date;            // YYYY-MM-DD
    std::string mood;            // Great, Good, Neutral, Tired, Stressed
    std::string highlight;       // One-line highlight
    std::string reflection;      // Freeform reflection
    int screenTimeGoalMin = 180; // Default 3h daily target
};

struct AppStat {
    std::string appName;
    Category category = Category::Other;
    int totalMin = 0;
    int sessions = 0;
    int pickups = 0;
};

struct DailySummary {
    std::string date;
    int totalMinutes = 0;
    int totalSessions = 0;
    int totalPickups = 0;
    int longestFocusMin = 0;       // Longest gap between pickups during waking hours (07:00-23:00)
    int longestSessionMin = 0;     // Longest single app session
    std::string longestSessionApp;
    std::string firstActivityTime;
    std::string lastActivityTime;
    int lateNightMinutes = 0;      // Minutes between 22:00-04:59
    int peakHour = 0;              // 0..23
    int peakHourMinutes = 0;
    int focusScore = 100;          // 0..100 score
    std::string topApp;
    int topAppMinutes = 0;
    std::string topCategory;
    int productiveMinutes = 0;
    int distractingMinutes = 0;
    std::map<Category, int> categoryMinutes;
    std::vector<AppStat> appStats; // Sorted descending by totalMin
    int hourlyMinutes[24] = {0};
    std::string autoNarrative;     // Auto-generated journal text
};

// Utility helpers for date/time
std::string todayDate();
std::string shiftDate(const std::string& date, int deltaDays);
std::string formatDuration(int minutes);
std::string formatHour(int hour);
bool isValidDate(const std::string& date);
bool isValidTime(const std::string& hhmm);
std::string trim(const std::string& s);
std::string toLower(const std::string& s);

} // namespace dayline
