#include "storage.hpp"
#include "categorizer.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace dayline {

Storage::Storage(const std::string& dataDir, const std::string& reportsDir)
    : dataDir_(dataDir),
      reportsDir_(reportsDir),
      eventsPath_(dataDir + "/events.csv"),
      notesPath_(dataDir + "/journal_notes.csv"),
      inboxPath_(dataDir + "/phone_inbox.csv"),
      rulesPath_(dataDir + "/category_rules.csv") {}

void Storage::ensureDirectories() const {
    std::error_code ec;
    fs::create_directories(dataDir_, ec);
    fs::create_directories(reportsDir_, ec);
}

std::vector<std::string> Storage::parseCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::string current;
    bool inQuotes = false;

    for (size_t i = 0; i < line.size(); ++i) {
        char ch = line[i];
        if (inQuotes) {
            if (ch == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    current.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                current.push_back(ch);
            }
        } else {
            if (ch == '"') {
                inQuotes = true;
            } else if (ch == ',') {
                fields.push_back(current);
                current.clear();
            } else if (ch != '\r') {
                current.push_back(ch);
            }
        }
    }
    fields.push_back(current);
    return fields;
}

std::string Storage::escapeCsvField(const std::string& field) {
    bool needsQuotes = false;
    for (char ch : field) {
        if (ch == ',' || ch == '"' || ch == '\n' || ch == '\r') {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes) return field;
    std::string out = "\"";
    for (char ch : field) {
        if (ch == '"') out += "\"\"";
        else out.push_back(ch);
    }
    out += "\"";
    return out;
}

bool Storage::parseEventRow(const std::vector<std::string>& cols, ActivityEvent& out) {
    // Expected columns: date,start_time,duration_min,app_name,category(optional),pickup(optional),note(optional)
    if (cols.size() < 4) return false;

    std::string date = trim(cols[0]);
    std::string time = trim(cols[1]);
    std::string durStr = trim(cols[2]);
    std::string app = trim(cols[3]);

    if (!isValidDate(date) || !isValidTime(time) || app.empty()) return false;

    int dur = 0;
    try {
        dur = std::stoi(durStr);
    } catch (...) {
        return false;
    }
    if (dur < 1 || dur > 24 * 60) return false;

    out.date = date;
    out.startTime = time;
    out.durationMin = dur;
    out.appName = app;

    if (cols.size() >= 5 && !trim(cols[4]).empty()) {
        std::string catStr = trim(cols[4]);
        Category parsed = categoryFromString(catStr);
        if (parsed == Category::Other && toLower(catStr) != "other") {
            out.category = Categorizer::categorize(app);
        } else {
            out.category = parsed;
        }
    } else {
        out.category = Categorizer::categorize(app);
    }

    if (cols.size() >= 6 && !trim(cols[5]).empty()) {
        std::string p = toLower(trim(cols[5]));
        out.isPickup = (p == "1" || p == "true" || p == "yes" || p == "y");
    } else {
        out.isPickup = true;
    }

    if (cols.size() >= 7) {
        out.note = trim(cols[6]);
    } else {
        out.note.clear();
    }

    out.id = out.computeKey();
    return true;
}

bool Storage::loadEvents(std::vector<ActivityEvent>& events) const {
    events.clear();
    std::ifstream in(eventsPath_);
    if (!in.is_open()) return false;

    std::string line;
    bool firstLine = true;
    while (std::getline(in, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;

        auto cols = parseCsvLine(trimmed);
        if (firstLine && !cols.empty() && toLower(trim(cols[0])) == "date") {
            firstLine = false;
            continue;
        }
        firstLine = false;

        ActivityEvent ev;
        if (parseEventRow(cols, ev)) {
            events.push_back(std::move(ev));
        }
    }

    std::sort(events.begin(), events.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
        if (a.date != b.date) return a.date < b.date;
        if (a.startTime != b.startTime) return a.startTime < b.startTime;
        return a.appName < b.appName;
    });
    return true;
}

bool Storage::saveEvents(const std::vector<ActivityEvent>& events) const {
    ensureDirectories();
    std::ofstream out(eventsPath_, std::ios::trunc);
    if (!out.is_open()) return false;

    out << "date,start_time,duration_min,app_name,category,pickup,note\n";
    for (const auto& ev : events) {
        out << escapeCsvField(ev.date) << ','
            << escapeCsvField(ev.startTime) << ','
            << ev.durationMin << ','
            << escapeCsvField(ev.appName) << ','
            << escapeCsvField(categoryToString(ev.category)) << ','
            << (ev.isPickup ? "1" : "0") << ','
            << escapeCsvField(ev.note) << '\n';
    }
    return true;
}

bool Storage::loadNotes(std::map<std::string, JournalNote>& notes) const {
    notes.clear();
    std::ifstream in(notesPath_);
    if (!in.is_open()) return false;

    std::string line;
    bool firstLine = true;
    while (std::getline(in, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;

        auto cols = parseCsvLine(trimmed);
        if (firstLine && !cols.empty() && toLower(trim(cols[0])) == "date") {
            firstLine = false;
            continue;
        }
        firstLine = false;

        if (cols.size() < 4) continue;
        JournalNote n;
        n.date = trim(cols[0]);
        if (!isValidDate(n.date)) continue;
        n.mood = trim(cols[1]);
        n.highlight = cols[2];
        n.reflection = cols[3];
        if (cols.size() >= 5 && !trim(cols[4]).empty()) {
            try {
                n.screenTimeGoalMin = std::max(30, std::stoi(trim(cols[4])));
            } catch (...) {
                n.screenTimeGoalMin = 180;
            }
        }
        notes[n.date] = std::move(n);
    }
    return true;
}

bool Storage::saveNotes(const std::map<std::string, JournalNote>& notes) const {
    ensureDirectories();
    std::ofstream out(notesPath_, std::ios::trunc);
    if (!out.is_open()) return false;

    out << "date,mood,highlight,reflection,goal_min\n";
    for (const auto& kv : notes) {
        const auto& n = kv.second;
        out << escapeCsvField(n.date) << ','
            << escapeCsvField(n.mood) << ','
            << escapeCsvField(n.highlight) << ','
            << escapeCsvField(n.reflection) << ','
            << n.screenTimeGoalMin << '\n';
    }
    return true;
}

bool Storage::loadRules(std::map<std::string, Category>& rules) const {
    rules.clear();
    std::ifstream in(rulesPath_);
    if (!in.is_open()) return false;

    std::string line;
    bool firstLine = true;
    while (std::getline(in, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        auto cols = parseCsvLine(trimmed);
        if (firstLine && !cols.empty() && toLower(trim(cols[0])) == "app_pattern") {
            firstLine = false;
            continue;
        }
        firstLine = false;
        if (cols.size() < 2) continue;
        std::string pattern = toLower(trim(cols[0]));
        if (pattern.empty()) continue;
        rules[pattern] = categoryFromString(cols[1]);
    }
    return true;
}

bool Storage::saveRules(const std::map<std::string, Category>& rules) const {
    ensureDirectories();
    std::ofstream out(rulesPath_, std::ios::trunc);
    if (!out.is_open()) return false;

    out << "app_pattern,category\n";
    for (const auto& kv : rules) {
        out << escapeCsvField(kv.first) << ','
            << escapeCsvField(categoryToString(kv.second)) << '\n';
    }
    return true;
}

int Storage::importCsvText(const std::string& csvText, std::vector<ActivityEvent>& events) const {
    std::set<std::string> seen;
    for (const auto& ev : events) {
        seen.insert(ev.computeKey());
    }

    int added = 0;
    std::istringstream iss(csvText);
    std::string line;
    while (std::getline(iss, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        auto cols = parseCsvLine(trimmed);
        if (!cols.empty() && toLower(trim(cols[0])) == "date") continue;

        ActivityEvent ev;
        if (parseEventRow(cols, ev)) {
            std::string key = ev.computeKey();
            if (seen.find(key) == seen.end()) {
                seen.insert(key);
                events.push_back(std::move(ev));
                ++added;
            }
        }
    }

    if (added > 0) {
        std::sort(events.begin(), events.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
            if (a.date != b.date) return a.date < b.date;
            if (a.startTime != b.startTime) return a.startTime < b.startTime;
            return a.appName < b.appName;
        });
        saveEvents(events);
    }
    return added;
}

void Storage::ensureInboxTemplate() const {
    ensureDirectories();
    if (fs::exists(inboxPath_)) return;
    std::ofstream out(inboxPath_);
    if (!out.is_open()) return;
    out << "# Dayline Auto-Sync Inbox\n";
    out << "# Append phone usage rows exported from Android/iOS Shortcuts/Tasker here.\n";
    out << "# Format: date,start_time,duration_min,app_name,category(optional),pickup(0/1),note(optional)\n";
    out << "date,start_time,duration_min,app_name,category,pickup,note\n";
}

int Storage::syncInbox(std::vector<ActivityEvent>& events) const {
    ensureInboxTemplate();
    std::ifstream in(inboxPath_);
    if (!in.is_open()) return 0;

    std::set<std::string> seen;
    for (const auto& ev : events) {
        seen.insert(ev.computeKey());
    }

    int added = 0;
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        auto cols = parseCsvLine(trimmed);
        if (!cols.empty() && toLower(trim(cols[0])) == "date") continue;

        ActivityEvent ev;
        if (parseEventRow(cols, ev)) {
            std::string key = ev.computeKey();
            if (seen.find(key) == seen.end()) {
                seen.insert(key);
                events.push_back(std::move(ev));
                ++added;
            }
        }
    }

    if (added > 0) {
        std::sort(events.begin(), events.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
            if (a.date != b.date) return a.date < b.date;
            if (a.startTime != b.startTime) return a.startTime < b.startTime;
            return a.appName < b.appName;
        });
        saveEvents(events);
    }
    return added;
}

std::string Storage::exportMarkdownReport(const DailySummary& summary,
                                          const std::vector<ActivityEvent>& dayEvents,
                                          const JournalNote& note) const {
    ensureDirectories();
    std::string path = reportsDir_ + "/dayline-" + summary.date + ".md";
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return "";

    out << "# Dayline Daily Journal — " << summary.date << "\n\n";
    out << "## Snapshot\n";
    out << "- **Total Screen Time:** " << formatDuration(summary.totalMinutes) << "\n";
    out << "- **Daily Goal:** " << formatDuration(note.screenTimeGoalMin)
        << (summary.totalMinutes <= note.screenTimeGoalMin ? " (Met)" : " (Over)") << "\n";
    out << "- **Focus Score:** " << summary.focusScore << "/100\n";
    out << "- **Phone Pickups:** " << summary.totalPickups << "\n";
    out << "- **Sessions Logged:** " << summary.totalSessions << "\n";
    out << "- **Longest Focus Gap:** " << formatDuration(summary.longestFocusMin) << "\n";
    out << "- **Most Used App:** " << (summary.topApp.empty() ? "—" : summary.topApp)
        << " (" << formatDuration(summary.topAppMinutes) << ")\n";
    out << "- **Peak Hour:** " << formatHour(summary.peakHour)
        << " (" << formatDuration(summary.peakHourMinutes) << ")\n";
    out << "- **Late-Night Screen Time:** " << formatDuration(summary.lateNightMinutes) << "\n\n";

    out << "## Auto-Generated Journal\n";
    out << summary.autoNarrative << "\n\n";

    out << "## Personal Reflection\n";
    out << "- **Mood:** " << (note.mood.empty() ? "Not set" : note.mood) << "\n";
    out << "- **Highlight:** " << (note.highlight.empty() ? "—" : note.highlight) << "\n";
    out << "- **Note:** " << (note.reflection.empty() ? "—" : note.reflection) << "\n\n";

    out << "## Top Apps\n";
    out << "| App | Category | Time | Sessions |\n";
    out << "|---|---|---:|---:|\n";
    for (const auto& st : summary.appStats) {
        out << "| " << st.appName << " | " << categoryToString(st.category)
            << " | " << formatDuration(st.totalMin) << " | " << st.sessions << " |\n";
    }

    out << "\n## Activity Timeline\n";
    for (const auto& ev : dayEvents) {
        out << "- `" << ev.startTime << "–" << ev.endTime() << "` **"
            << ev.appName << "** (" << categoryToString(ev.category) << ", "
            << formatDuration(ev.durationMin) << ")";
        if (!ev.note.empty()) out << " — " << ev.note;
        out << "\n";
    }

    return path;
}

} // namespace dayline
