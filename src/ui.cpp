#include "ui.hpp"
#include "analytics.hpp"
#include "categorizer.hpp"
#include "simulator.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <ctime>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#else
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace dayline {

namespace {

// ANSI color helpers
const char* RESET   = "\033[0m";
const char* BOLD    = "\033[1m";
const char* CYAN    = "\033[36m";
const char* BCYAN   = "\033[96m";
const char* GREEN   = "\033[32m";
const char* BGREEN  = "\033[92m";
const char* YELLOW  = "\033[33m";
const char* BYELLOW = "\033[93m";
const char* BRED    = "\033[91m";
const char* MAGENTA = "\033[35m";
const char* BBLUE   = "\033[94m";
const char* WHITE   = "\033[97m";
const char* GRAY    = "\033[90m";
const char* BG_DARK = "\033[48;5;236m";
const char* BG_CYAN = "\033[48;5;31m";

const char* categoryColor(Category c) {
    switch (c) {
        case Category::Productivity:  return BGREEN;
        case Category::Communication: return BCYAN;
        case Category::Social:        return MAGENTA;
        case Category::Media:         return BYELLOW;
        case Category::Health:        return GREEN;
        case Category::Finance:       return BBLUE;
        case Category::Utilities:     return WHITE;
        case Category::Other:         return GRAY;
    }
    return GRAY;
}

std::string makeBar(int value, int maxVal, int width) {
    if (maxVal <= 0 || value <= 0) return std::string(width, '-');
    int filled = static_cast<int>((static_cast<double>(value) / maxVal) * width + 0.5);
    filled = std::clamp(filled, 1, width);
    std::string out;
    out.reserve(width * 3);
    for (int i = 0; i < filled; ++i) out += "█";
    for (int i = filled; i < width; ++i) out += "░";
    return out;
}

std::string wrapText(const std::string& text, size_t maxWidth, const std::string& indent = "  ") {
    std::istringstream iss(text);
    std::string word, line, out;
    while (iss >> word) {
        if (line.empty()) {
            line = word;
        } else if (line.size() + 1 + word.size() <= maxWidth) {
            line += " " + word;
        } else {
            out += indent + line + "\n";
            line = word;
        }
    }
    if (!line.empty()) {
        out += indent + line + "\n";
    }
    return out;
}

std::string truncateStr(const std::string& s, size_t maxLen) {
    if (s.size() <= maxLen) return s;
    if (maxLen <= 3) return s.substr(0, maxLen);
    return s.substr(0, maxLen - 3) + "...";
}

} // namespace

DaylineUI::DaylineUI(Storage& storage,
                     std::vector<ActivityEvent>& events,
                     std::map<std::string, JournalNote>& notes,
                     const std::string& initialDate,
                     bool startWatchMode)
    : storage_(storage),
      events_(events),
      notes_(notes),
      activeDate_(isValidDate(initialDate) ? initialDate : todayDate()),
      watchMode_(startWatchMode) {}

void DaylineUI::setupConsole() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        if (GetConsoleMode(hOut, &mode)) {
            SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#endif
}

void DaylineUI::restoreConsole() {
    std::cout << RESET << std::flush;
}

void DaylineUI::clearScreen() const {
    std::cout << "\033[2J\033[H";
}

int DaylineUI::readKeyTimeout(int timeoutMs) const {
#ifdef _WIN32
    int elapsed = 0;
    const int step = 40;
    while (elapsed < timeoutMs) {
        if (_kbhit()) {
            int ch = _getch();
            if (ch == 0 || ch == 224) {
                int ext = _getch();
                if (ext == 72) return 1001; // Up
                if (ext == 80) return 1002; // Down
                if (ext == 75) return 1003; // Left
                if (ext == 77) return 1004; // Right
                return -1;
            }
            return ch;
        }
        Sleep(step);
        elapsed += step;
    }
    return -1;
#else
    struct termios oldt{}, newt{};
    tcgetattr(STDIN_FILENO, &oldt);
    newt = oldt;
    newt.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);

    fd_set set;
    FD_ZERO(&set);
    FD_SET(STDIN_FILENO, &set);
    struct timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;

    int res = select(STDIN_FILENO + 1, &set, nullptr, nullptr, &tv);
    int key = -1;
    if (res > 0) {
        unsigned char c = 0;
        if (read(STDIN_FILENO, &c, 1) == 1) {
            if (c == 27) {
                char seq[2];
                if (read(STDIN_FILENO, &seq[0], 1) == 1 && read(STDIN_FILENO, &seq[1], 1) == 1) {
                    if (seq[0] == '[') {
                        if (seq[1] == 'A') key = 1001;
                        else if (seq[1] == 'B') key = 1002;
                        else if (seq[1] == 'D') key = 1003;
                        else if (seq[1] == 'C') key = 1004;
                    }
                }
            } else {
                key = c;
            }
        }
    }
    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    return key;
#endif
}

std::string DaylineUI::promptLine(const std::string& label, const std::string& defaultVal) const {
    std::cout << "\n" << BCYAN << "  > " << RESET << label;
    if (!defaultVal.empty()) {
        std::cout << GRAY << " [" << defaultVal << "]" << RESET;
    }
    std::cout << ": " << std::flush;

    std::string input;
    std::getline(std::cin, input);
    input = trim(input);
    if (input.empty()) return defaultVal;
    return input;
}

JournalNote& DaylineUI::ensureNote(const std::string& date) {
    auto it = notes_.find(date);
    if (it == notes_.end()) {
        JournalNote n;
        n.date = date;
        n.mood = "Good";
        n.screenTimeGoalMin = 180;
        it = notes_.emplace(date, std::move(n)).first;
    }
    return it->second;
}

std::vector<ActivityEvent> DaylineUI::filteredDayEvents() const {
    auto day = Analytics::eventsForDate(events_, activeDate_);
    std::vector<ActivityEvent> out;
    std::string q = toLower(trim(searchQuery_));
    for (const auto& ev : day) {
        if (filterCategoryIdx_ >= 0 && static_cast<int>(ev.category) != filterCategoryIdx_) {
            continue;
        }
        if (!q.empty()) {
            std::string hay = toLower(ev.appName + " " + ev.note + " " + categoryToString(ev.category));
            if (hay.find(q) == std::string::npos) continue;
        }
        out.push_back(ev);
    }
    return out;
}

void DaylineUI::setStatus(const std::string& msg) {
    statusMsg_ = msg;
    statusTicks_ = 4;
}

void DaylineUI::shiftActiveDate(int deltaDays) {
    activeDate_ = shiftDate(activeDate_, deltaDays);
    timelineSelected_ = 0;
    timelineScroll_ = 0;
}

void DaylineUI::handleAddEvent() {
    clearScreen();
    std::cout << BCYAN << BOLD << "  DAYLINE — Log Phone Activity" << RESET << "\n";
    std::cout << GRAY << "  ──────────────────────────────────────────────────────────" << RESET << "\n";

    std::string date = promptLine("Date (YYYY-MM-DD)", activeDate_);
    if (!isValidDate(date)) {
        setStatus("Invalid date format (expected YYYY-MM-DD).");
        return;
    }

    std::time_t now = std::time(nullptr);
    std::tm localTm{};
#ifdef _WIN32
    localtime_s(&localTm, &now);
#else
    localtime_r(&now, &localTm);
#endif
    char defaultTime[8];
    std::snprintf(defaultTime, sizeof(defaultTime), "%02d:%02d", localTm.tm_hour, localTm.tm_min);

    std::string timeStr = promptLine("Start time (HH:MM)", defaultTime);
    if (!isValidTime(timeStr)) {
        setStatus("Invalid time format (expected HH:MM).");
        return;
    }

    std::string durStr = promptLine("Duration in minutes", "15");
    int dur = 0;
    try {
        dur = std::stoi(durStr);
    } catch (...) {
        dur = 0;
    }
    if (dur < 1 || dur > 24 * 60) {
        setStatus("Duration must be between 1 and 1440 minutes.");
        return;
    }

    std::string app = promptLine("App name (e.g., WhatsApp, Notion, YouTube)");
    if (app.empty()) {
        setStatus("Cancelled: app name cannot be empty.");
        return;
    }

    Category autoCat = Categorizer::categorize(app);
    std::string catStr = promptLine("Category (auto-detected)", categoryToString(autoCat));
    Category finalCat = categoryFromString(catStr);
    if (finalCat == Category::Other && toLower(catStr) != "other") {
        finalCat = autoCat;
    }

    std::string note = promptLine("Optional context note", "");

    ActivityEvent ev;
    ev.date = date;
    ev.startTime = timeStr;
    ev.durationMin = dur;
    ev.appName = app;
    ev.category = finalCat;
    ev.isPickup = true;
    ev.note = note;
    ev.id = ev.computeKey();

    events_.push_back(ev);
    std::sort(events_.begin(), events_.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
        if (a.date != b.date) return a.date < b.date;
        if (a.startTime != b.startTime) return a.startTime < b.startTime;
        return a.appName < b.appName;
    });
    storage_.saveEvents(events_);
    activeDate_ = date;
    setStatus("Logged " + app + " (" + formatDuration(dur) + ", " + categoryToString(finalCat) + ").");
}

void DaylineUI::handleExport(const DailySummary& summary,
                             const std::vector<ActivityEvent>& dayEvents,
                             const JournalNote& note) {
    std::string path = storage_.exportMarkdownReport(summary, dayEvents, note);
    if (path.empty()) {
        setStatus("Failed to export report.");
    } else {
        setStatus("Exported journal report to " + path);
    }
}

void DaylineUI::renderHeader(const DailySummary& summary) const {
    const char* scoreCol = BGREEN;
    if (summary.focusScore < 50) scoreCol = BRED;
    else if (summary.focusScore < 75) scoreCol = BYELLOW;

    std::cout << BG_DARK << "  " << BCYAN << BOLD << "DAYLINE" << RESET << BG_DARK
              << GRAY << "  Auto Phone Activity Journal" << RESET << BG_DARK
              << "        " << WHITE << BOLD << activeDate_ << RESET << BG_DARK;
    if (activeDate_ == todayDate()) {
        std::cout << BGREEN << " (Today)" << RESET << BG_DARK;
    }
    std::cout << "    " << scoreCol << BOLD << "Focus " << summary.focusScore << "/100" << RESET << BG_DARK;
    if (watchMode_) {
        std::cout << "  " << BGREEN << "● LIVE" << RESET << BG_DARK;
    }
    std::cout << "  " << RESET << "\n";
}

void DaylineUI::renderTabs() const {
    const char* names[] = {"1 Overview", "2 Timeline", "3 Insights", "4 Journal", "5 Auto-Sync"};
    std::cout << "  ";
    for (int i = 0; i < 5; ++i) {
        if (static_cast<int>(activeTab_) == i) {
            std::cout << BG_CYAN << WHITE << BOLD << " " << names[i] << " " << RESET << " ";
        } else {
            std::cout << GRAY << " " << names[i] << " " << RESET << " ";
        }
    }
    std::cout << "\n";
    std::cout << GRAY << "  ────────────────────────────────────────────────────────────────────────────" << RESET << "\n";
}

void DaylineUI::renderOverview(const DailySummary& summary, const JournalNote& note) const {
    bool underGoal = summary.totalMinutes <= note.screenTimeGoalMin;
    std::cout << "\n";
    // KPI Strip
    std::cout << "  " << BOLD << WHITE << "Screen Time: " << RESET
              << (underGoal ? BGREEN : BYELLOW) << BOLD << formatDuration(summary.totalMinutes) << RESET
              << GRAY << " / " << formatDuration(note.screenTimeGoalMin) << " goal" << RESET
              << "     " << BOLD << WHITE << "Pickups: " << RESET << BCYAN << summary.totalPickups << RESET
              << "     " << BOLD << WHITE << "Focus Gap: " << RESET << BGREEN << formatDuration(summary.longestFocusMin) << RESET
              << "     " << BOLD << WHITE << "Status: " << RESET << CYAN << Analytics::focusLabel(summary.focusScore) << RESET
              << "\n\n";

    // Auto-generated daily journal
    std::cout << "  " << BCYAN << BOLD << "✦ Auto-Generated Daily Journal" << RESET << "\n";
    std::cout << WHITE << wrapText(summary.autoNarrative, 74, "    ") << RESET << "\n";

    // Category Breakdown Bars
    std::cout << "  " << BCYAN << BOLD << "Category Breakdown" << RESET << "\n";
    if (summary.categoryMinutes.empty()) {
        std::cout << GRAY << "    No sessions recorded for this day.\n" << RESET;
    } else {
        std::vector<std::pair<Category, int>> cats(summary.categoryMinutes.begin(), summary.categoryMinutes.end());
        std::sort(cats.begin(), cats.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;
        });
        int maxCat = cats.front().second;
        for (const auto& kv : cats) {
            double pct = summary.totalMinutes > 0
                ? (100.0 * kv.second / summary.totalMinutes) : 0.0;
            std::cout << "    " << categoryColor(kv.first)
                      << std::left << std::setw(14) << categoryToString(kv.first) << RESET
                      << categoryColor(kv.first) << makeBar(kv.second, maxCat, 28) << RESET
                      << "  " << std::right << std::setw(6) << formatDuration(kv.second)
                      << GRAY << "  (" << std::fixed << std::setprecision(0) << pct << "%)" << RESET << "\n";
        }
    }

    // Compact 24-Hour Activity Strip
    std::cout << "\n  " << BCYAN << BOLD << "24-Hour Activity Rhythm" << RESET
              << GRAY << "  (Peak: " << formatHour(summary.peakHour)
              << " · " << formatDuration(summary.peakHourMinutes) << ")" << RESET << "\n    ";
    int maxHr = 1;
    for (int h = 0; h < 24; ++h) maxHr = std::max(maxHr, summary.hourlyMinutes[h]);
    static const char* blocks[] = {"·", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
    for (int h = 0; h < 24; ++h) {
        int val = summary.hourlyMinutes[h];
        int level = val == 0 ? 0 : std::clamp((val * 8 + maxHr - 1) / maxHr, 1, 8);
        const char* col = (h >= 22 || h < 5) ? MAGENTA : (val == 0 ? GRAY : BCYAN);
        std::cout << col << blocks[level] << "  " << RESET;
    }
    std::cout << "\n    " << GRAY << "00    02    04    06    08    10    12    14    16    18    20    22" << RESET << "\n";
}

void DaylineUI::renderTimeline(const std::vector<ActivityEvent>& filtered) const {
    std::string filterName = filterCategoryIdx_ < 0
        ? "All"
        : categoryToString(static_cast<Category>(filterCategoryIdx_));
    std::cout << "\n  " << BCYAN << BOLD << "Activity Timeline" << RESET
              << GRAY << "  (" << filtered.size() << " sessions"
              << " · Filter: " << WHITE << filterName << GRAY;
    if (!searchQuery_.empty()) {
        std::cout << " · Search: \"" << WHITE << searchQuery_ << GRAY << "\"";
    }
    std::cout << ")" << RESET << "\n";
    std::cout << GRAY << "  Keys: [j/k or ↑/↓] Move  [f] Filter  [/] Search  [d] Delete  [a] Add" << RESET << "\n\n";

    if (filtered.empty()) {
        std::cout << GRAY << "    No matching sessions for " << activeDate_ << ".\n" << RESET;
        return;
    }

    const int pageSize = 12;
    int maxScroll = std::max(0, static_cast<int>(filtered.size()) - pageSize);
    int scroll = std::clamp(timelineScroll_, 0, maxScroll);
    int endIdx = std::min(static_cast<int>(filtered.size()), scroll + pageSize);

    for (int i = scroll; i < endIdx; ++i) {
        const auto& ev = filtered[i];
        bool selected = (i == timelineSelected_);
        if (selected) {
            std::cout << BG_DARK << BCYAN << "▸ " << RESET << BG_DARK;
        } else {
            std::cout << "  ";
        }
        std::cout << WHITE << ev.startTime << "–" << ev.endTime() << RESET << (selected ? BG_DARK : "")
                  << "  " << categoryColor(ev.category) << "[" << categoryShortTag(ev.category) << "]" << RESET << (selected ? BG_DARK : "")
                  << "  " << std::left << std::setw(15) << truncateStr(ev.appName, 14)
                  << " " << std::right << std::setw(5) << formatDuration(ev.durationMin)
                  << "  " << (ev.isPickup ? std::string(YELLOW) + "↑" + RESET : " ") << (selected ? BG_DARK : "")
                  << " " << GRAY << truncateStr(ev.note, 26) << RESET << "\n";
    }
    if (filtered.size() > static_cast<size_t>(pageSize)) {
        std::cout << GRAY << "\n  Showing " << (scroll + 1) << "–" << endIdx
                  << " of " << filtered.size() << RESET << "\n";
    }
}

void DaylineUI::renderInsights(const DailySummary& summary) const {
    std::cout << "\n  " << BCYAN << BOLD << "Top Apps — " << activeDate_ << RESET << "\n";
    if (summary.appStats.empty()) {
        std::cout << GRAY << "    No app usage recorded for this day.\n" << RESET;
    } else {
        int maxMin = summary.appStats.front().totalMin;
        size_t limit = std::min<size_t>(8, summary.appStats.size());
        for (size_t i = 0; i < limit; ++i) {
            const auto& st = summary.appStats[i];
            std::cout << "    " << std::left << std::setw(14) << truncateStr(st.appName, 13)
                      << " " << categoryColor(st.category) << makeBar(st.totalMin, maxMin, 24) << RESET
                      << "  " << std::right << std::setw(6) << formatDuration(st.totalMin)
                      << GRAY << "  (" << st.sessions << (st.sessions == 1 ? " sess)" : " sess)") << RESET << "\n";
        }
    }

    // 7-day trend
    std::cout << "\n  " << BCYAN << BOLD << "7-Day Screen Time Trend" << RESET << "\n";
    std::vector<std::pair<std::string, int>> days;
    int maxDay = 1;
    for (int d = -6; d <= 0; ++d) {
        std::string dt = shiftDate(activeDate_, d);
        auto evs = Analytics::eventsForDate(events_, dt);
        int mins = 0;
        for (const auto& ev : evs) mins += ev.durationMin;
        days.push_back({dt, mins});
        maxDay = std::max(maxDay, mins);
    }
    for (const auto& kv : days) {
        bool isCur = (kv.first == activeDate_);
        std::cout << "    " << (isCur ? BCYAN : GRAY) << kv.first.substr(5) << RESET
                  << "  " << (kv.second == 0 ? GRAY : (isCur ? BGREEN : CYAN))
                  << makeBar(kv.second, maxDay, 28) << RESET
                  << "  " << std::right << std::setw(6) << formatDuration(kv.second) << "\n";
    }
}

void DaylineUI::renderJournal(const DailySummary& summary, const JournalNote& note) const {
    std::cout << "\n  " << BCYAN << BOLD << "✦ Auto-Summary (" << activeDate_ << ")" << RESET << "\n";
    std::cout << WHITE << wrapText(summary.autoNarrative, 74, "    ") << RESET << "\n";

    std::cout << "  " << BCYAN << BOLD << "Personal Journal Entry" << RESET
              << GRAY << "  (Keys: [m] Mood  [h] Highlight  [n] Note  [g] Goal)" << RESET << "\n\n";
    std::cout << "    " << BOLD << "Mood:       " << RESET << BYELLOW << (note.mood.empty() ? "Not set" : note.mood) << RESET << "\n";
    std::cout << "    " << BOLD << "Daily Goal: " << RESET << BCYAN << formatDuration(note.screenTimeGoalMin) << RESET << "\n";
    std::cout << "    " << BOLD << "Highlight:  " << RESET << WHITE << (note.highlight.empty() ? "(press [h] to add)" : note.highlight) << RESET << "\n";
    std::cout << "    " << BOLD << "Reflection: " << RESET << "\n";
    if (note.reflection.empty()) {
        std::cout << GRAY << "      (press [n] to write a reflection for this day)\n" << RESET;
    } else {
        std::cout << WHITE << wrapText(note.reflection, 70, "      ") << RESET;
    }
}

void DaylineUI::renderSync(const DailySummary& summary) const {
    std::cout << "\n  " << BCYAN << BOLD << "Automatic Sync & Phone Data Import" << RESET << "\n\n";
    std::cout << "    " << BOLD << "Live Watch Mode:  " << RESET
              << (watchMode_ ? (std::string(BGREEN) + "ON (polling inbox every 1s)" + RESET)
                             : (std::string(GRAY) + "OFF (press [w] to enable)" + RESET)) << "\n";
    std::cout << "    " << BOLD << "Inbox File:       " << RESET << WHITE << storage_.inboxPath() << RESET << "\n";
    std::cout << "    " << BOLD << "Events Store:     " << RESET << WHITE << storage_.eventsPath()
              << GRAY << " (" << events_.size() << " total events)" << RESET << "\n";
    std::cout << "    " << BOLD << "Reports Folder:   " << RESET << WHITE << storage_.reportsDir() << RESET << "\n\n";

    std::cout << "  " << BCYAN << BOLD << "CSV Row Format for Auto-Import" << RESET << "\n";
    std::cout << GRAY << "    date,start_time,duration_min,app_name,category,pickup,note\n" << RESET;
    std::cout << WHITE << "    " << activeDate_ << ",14:30,15,Notion,Productivity,1,Afternoon planning\n\n" << RESET;

    std::cout << "  " << BCYAN << BOLD << "Quick Actions" << RESET << "\n";
    std::cout << "    " << BCYAN << "[w]" << RESET << " Toggle live inbox auto-watch\n";
    std::cout << "    " << BCYAN << "[s]" << RESET << " Sync inbox now\n";
    std::cout << "    " << BCYAN << "[r]" << RESET << " Simulate a live auto-captured phone event\n";
    std::cout << "    " << BCYAN << "[a]" << RESET << " Manually log an event\n";
    std::cout << "    " << BCYAN << "[e]" << RESET << " Export Markdown journal report for " << summary.date << "\n";
}

void DaylineUI::renderFooter() const {
    std::cout << "\n" << GRAY << "  ────────────────────────────────────────────────────────────────────────────" << RESET << "\n";
    if (!statusMsg_.empty()) {
        std::cout << "  " << BGREEN << "ℹ " << statusMsg_ << RESET << "\n";
    }
    std::cout << "  " << GRAY
              << "[1-5] Tabs  "
              << "[[ / ]] Day  "
              << "[t] Today  "
              << "[s] Sync  "
              << "[r] Simulate  "
              << "[a] Add  "
              << "[e] Export  "
              << "[q] Quit"
              << RESET << std::flush;
}

void DaylineUI::render() {
    auto dayEvents = Analytics::eventsForDate(events_, activeDate_);
    auto& note = ensureNote(activeDate_);
    auto summary = Analytics::summarizeDay(activeDate_, dayEvents, note.screenTimeGoalMin);

    clearScreen();
    renderHeader(summary);
    renderTabs();

    switch (activeTab_) {
        case Tab::Overview: renderOverview(summary, note); break;
        case Tab::Timeline: renderTimeline(filteredDayEvents()); break;
        case Tab::Insights: renderInsights(summary); break;
        case Tab::Journal:  renderJournal(summary, note); break;
        case Tab::Sync:     renderSync(summary); break;
    }

    renderFooter();
}

void DaylineUI::run() {
    setupConsole();
    while (running_) {
        render();

        int key = readKeyTimeout(watchMode_ ? 1000 : 5000);
        if (key == -1) {
            if (watchMode_) {
                int added = storage_.syncInbox(events_);
                if (added > 0) {
                    setStatus("Auto-synced " + std::to_string(added) + " new phone event(s) from inbox.");
                }
            }
            if (statusTicks_ > 0 && --statusTicks_ == 0) {
                statusMsg_.clear();
            }
            continue;
        }

        auto dayEvents = Analytics::eventsForDate(events_, activeDate_);
        auto& note = ensureNote(activeDate_);
        auto summary = Analytics::summarizeDay(activeDate_, dayEvents, note.screenTimeGoalMin);

        if (key == 'q' || key == 'Q') {
            running_ = false;
        } else if (key == '1') {
            activeTab_ = Tab::Overview;
        } else if (key == '2') {
            activeTab_ = Tab::Timeline;
        } else if (key == '3') {
            activeTab_ = Tab::Insights;
        } else if (key == '4') {
            activeTab_ = Tab::Journal;
        } else if (key == '5') {
            activeTab_ = Tab::Sync;
        } else if (key == '[' || key == 1003) {
            shiftActiveDate(-1);
        } else if (key == ']' || key == 1004) {
            shiftActiveDate(1);
        } else if (key == 't' || key == 'T') {
            activeDate_ = todayDate();
            timelineSelected_ = 0;
            timelineScroll_ = 0;
            setStatus("Jumped to today (" + activeDate_ + ").");
        } else if (key == 's' || key == 'S') {
            int added = storage_.syncInbox(events_);
            setStatus(added > 0
                ? "Synced " + std::to_string(added) + " new event(s) from " + storage_.inboxPath()
                : "Inbox is up to date (0 new events).");
        } else if (key == 'w' || key == 'W') {
            watchMode_ = !watchMode_;
            setStatus(watchMode_ ? "Live auto-watch enabled." : "Live auto-watch paused.");
        } else if (key == 'r' || key == 'R') {
            ActivityEvent ev = Simulator::generateLiveEvent(activeDate_);
            events_.push_back(ev);
            std::sort(events_.begin(), events_.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
                if (a.date != b.date) return a.date < b.date;
                if (a.startTime != b.startTime) return a.startTime < b.startTime;
                return a.appName < b.appName;
            });
            storage_.saveEvents(events_);
            setStatus("Auto-captured " + ev.appName + " (" + formatDuration(ev.durationMin)
                      + ") at " + ev.startTime + ".");
        } else if (key == 'a' || key == 'A') {
            handleAddEvent();
        } else if (key == 'e' || key == 'E') {
            handleExport(summary, dayEvents, note);
        } else if (activeTab_ == Tab::Timeline) {
            auto filtered = filteredDayEvents();
            if (key == 'j' || key == 'J' || key == 1002) {
                if (timelineSelected_ + 1 < static_cast<int>(filtered.size())) {
                    ++timelineSelected_;
                    if (timelineSelected_ >= timelineScroll_ + 12) ++timelineScroll_;
                }
            } else if (key == 'k' || key == 'K' || key == 1001) {
                if (timelineSelected_ > 0) {
                    --timelineSelected_;
                    if (timelineSelected_ < timelineScroll_) --timelineScroll_;
                }
            } else if (key == 'f' || key == 'F') {
                filterCategoryIdx_ = (filterCategoryIdx_ >= 7) ? -1 : filterCategoryIdx_ + 1;
                timelineSelected_ = 0;
                timelineScroll_ = 0;
            } else if (key == '/') {
                searchQuery_ = promptLine("Search app/note (blank to clear)", "");
                timelineSelected_ = 0;
                timelineScroll_ = 0;
            } else if (key == 'd' || key == 'D') {
                if (timelineSelected_ >= 0 && timelineSelected_ < static_cast<int>(filtered.size())) {
                    std::string targetKey = filtered[timelineSelected_].computeKey();
                    auto it = std::find_if(events_.begin(), events_.end(), [&](const ActivityEvent& e) {
                        return e.computeKey() == targetKey;
                    });
                    if (it != events_.end()) {
                        std::string app = it->appName;
                        events_.erase(it);
                        storage_.saveEvents(events_);
                        if (timelineSelected_ > 0 && timelineSelected_ >= static_cast<int>(filtered.size()) - 1) {
                            --timelineSelected_;
                        }
                        setStatus("Deleted session: " + app);
                    }
                }
            }
        } else if (activeTab_ == Tab::Journal) {
            static const std::vector<std::string> moods = {"Great", "Good", "Neutral", "Tired", "Stressed"};
            if (key == 'm' || key == 'M') {
                auto it = std::find(moods.begin(), moods.end(), note.mood);
                size_t idx = (it == moods.end()) ? 0 : (static_cast<size_t>(it - moods.begin()) + 1) % moods.size();
                note.mood = moods[idx];
                storage_.saveNotes(notes_);
                setStatus("Mood updated to " + note.mood + ".");
            } else if (key == 'h' || key == 'H') {
                note.highlight = promptLine("Daily highlight", note.highlight);
                storage_.saveNotes(notes_);
                setStatus("Saved highlight.");
            } else if (key == 'n' || key == 'N') {
                note.reflection = promptLine("Daily reflection", note.reflection);
                storage_.saveNotes(notes_);
                setStatus("Saved reflection.");
            } else if (key == 'g' || key == 'G') {
                std::string g = promptLine("Daily screen time goal (minutes)", std::to_string(note.screenTimeGoalMin));
                try {
                    note.screenTimeGoalMin = std::clamp(std::stoi(g), 30, 720);
                    storage_.saveNotes(notes_);
                    setStatus("Updated daily goal to " + formatDuration(note.screenTimeGoalMin) + ".");
                } catch (...) {
                    setStatus("Invalid goal number.");
                }
            }
        }
    }
    restoreConsole();
    std::cout << "\n  Goodbye from Dayline! Your journal is saved in " << storage_.dataDir() << "/\n";
}

void DaylineUI::printSummary(const DailySummary& summary,
                             const JournalNote& note,
                             const std::vector<ActivityEvent>& dayEvents,
                             bool /*useColor*/) {
    std::cout << "==========================================================\n";
    std::cout << "  DAYLINE — Automatic Daily Phone Activity Journal\n";
    std::cout << "  Date: " << summary.date << "\n";
    std::cout << "==========================================================\n";
    std::cout << "  Screen Time:     " << formatDuration(summary.totalMinutes)
              << " (Goal: " << formatDuration(note.screenTimeGoalMin) << ")\n";
    std::cout << "  Focus Score:     " << summary.focusScore << "/100 ("
              << Analytics::focusLabel(summary.focusScore) << ")\n";
    std::cout << "  Pickups:         " << summary.totalPickups << "\n";
    std::cout << "  Sessions:        " << summary.totalSessions << "\n";
    std::cout << "  Longest Gap:     " << formatDuration(summary.longestFocusMin) << "\n";
    std::cout << "  Top App:         " << (summary.topApp.empty() ? "-" : summary.topApp)
              << " (" << formatDuration(summary.topAppMinutes) << ")\n";
    std::cout << "  Peak Hour:       " << formatHour(summary.peakHour)
              << " (" << formatDuration(summary.peakHourMinutes) << ")\n";
    std::cout << "  Late-Night Use:  " << formatDuration(summary.lateNightMinutes) << "\n";
    std::cout << "\nAuto-Generated Journal:\n";
    std::cout << wrapText(summary.autoNarrative, 70, "  ");
    if (!dayEvents.empty()) {
        std::cout << "\nTimeline (" << dayEvents.size() << " events):\n";
        for (const auto& ev : dayEvents) {
            std::cout << "  " << ev.startTime << "-" << ev.endTime() << "  "
                      << "[" << categoryShortTag(ev.category) << "]  "
                      << std::left << std::setw(14) << ev.appName << " "
                      << std::right << std::setw(4) << formatDuration(ev.durationMin);
            if (!ev.note.empty()) std::cout << "  | " << ev.note;
            std::cout << "\n";
        }
    }
    std::cout << "==========================================================\n";
}

} // namespace dayline
