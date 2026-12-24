#include "simulator.hpp"
#include "categorizer.hpp"

#include <cstdio>
#include <ctime>
#include <random>

namespace dayline {

namespace {
ActivityEvent makeEvent(const std::string& date,
                        const std::string& start,
                        int dur,
                        const std::string& app,
                        bool pickup,
                        const std::string& note) {
    ActivityEvent ev;
    ev.date = date;
    ev.startTime = start;
    ev.durationMin = dur;
    ev.appName = app;
    ev.category = Categorizer::categorize(app);
    ev.isPickup = pickup;
    ev.note = note;
    ev.id = ev.computeKey();
    return ev;
}
} // namespace

void Simulator::seedSampleData(std::vector<ActivityEvent>& events,
                               std::map<std::string, JournalNote>& notes) {
    events.clear();
    notes.clear();

    std::string today = todayDate();
    std::string d1 = shiftDate(today, -1);
    std::string d2 = shiftDate(today, -2);
    std::string d3 = shiftDate(today, -3);

    // Today — balanced productive day
    events.push_back(makeEvent(today, "07:18", 6,  "Clock",           true,  "Morning alarm dismissed"));
    events.push_back(makeEvent(today, "07:26", 12, "WhatsApp",        true,  "Family morning messages"));
    events.push_back(makeEvent(today, "07:45", 14, "Strava",          true,  "Morning 3km jog check-in"));
    events.push_back(makeEvent(today, "08:20", 11, "Gmail",           true,  "Triaged morning inbox"));
    events.push_back(makeEvent(today, "08:40", 22, "Notion",          true,  "Planned sprint tasks"));
    events.push_back(makeEvent(today, "10:35", 16, "Instagram",       true,  "Coffee break scroll"));
    events.push_back(makeEvent(today, "10:55", 9,  "Slack",           false, "Quick team standup reply"));
    events.push_back(makeEvent(today, "12:15", 24, "YouTube",         true,  "Lunch tech video"));
    events.push_back(makeEvent(today, "12:42", 8,  "Splitwise",       false, "Logged lunch expense"));
    events.push_back(makeEvent(today, "14:20", 18, "Obsidian",        true,  "Captured architecture notes"));
    events.push_back(makeEvent(today, "16:10", 10, "WhatsApp",        true,  "Evening plans check"));
    events.push_back(makeEvent(today, "16:25", 15, "Spotify",         false, "Focus playlist queued"));
    events.push_back(makeEvent(today, "18:30", 14, "Google Maps",     true,  "Commute home navigation"));
    events.push_back(makeEvent(today, "20:05", 26, "Kindle",          true,  "Evening reading chapter"));
    events.push_back(makeEvent(today, "21:15", 12, "YouTube",         true,  "Short wind-down clip"));

    // Yesterday — slightly heavy social/media day
    events.push_back(makeEvent(d1, "07:40", 15, "Instagram",  true,  "Morning feed check"));
    events.push_back(makeEvent(d1, "08:10", 18, "Gmail",      true,  "Work emails"));
    events.push_back(makeEvent(d1, "09:15", 25, "Reddit",     true,  "Read programming threads"));
    events.push_back(makeEvent(d1, "11:00", 14, "WhatsApp",   true,  "Project coordination"));
    events.push_back(makeEvent(d1, "12:30", 38, "YouTube",    true,  "Documentary at lunch"));
    events.push_back(makeEvent(d1, "14:10", 20, "Notion",     true,  "Meeting notes"));
    events.push_back(makeEvent(d1, "15:40", 19, "TikTok",     true,  "Afternoon slump scroll"));
    events.push_back(makeEvent(d1, "17:15", 12, "Google Pay", true,  "Grocery payment"));
    events.push_back(makeEvent(d1, "19:30", 28, "Netflix",    true,  "Episode during dinner"));
    events.push_back(makeEvent(d1, "21:40", 22, "Instagram",  true,  "Caught up with friends"));
    events.push_back(makeEvent(d1, "22:35", 24, "YouTube",    true,  "Late-night browsing"));

    // 2 days ago — deep focus day
    events.push_back(makeEvent(d2, "07:12", 8,  "Headspace",  true,  "Morning breathing session"));
    events.push_back(makeEvent(d2, "08:05", 20, "Calendar",   true,  "Time-blocked deep work"));
    events.push_back(makeEvent(d2, "10:45", 12, "WhatsApp",   true,  "Mid-morning check-in"));
    events.push_back(makeEvent(d2, "12:50", 18, "Spotify",    true,  "Walk with podcast"));
    events.push_back(makeEvent(d2, "15:30", 16, "Anki",       true,  "Flashcard review"));
    events.push_back(makeEvent(d2, "17:20", 10, "Gmail",      true,  "End-of-day replies"));
    events.push_back(makeEvent(d2, "19:15", 24, "Duolingo",   true,  "Evening language streak"));
    events.push_back(makeEvent(d2, "20:50", 19, "Kindle",     true,  "Read before bed"));

    // 3 days ago — travel / communication heavy
    events.push_back(makeEvent(d3, "06:55", 10, "Weather",     true,  "Checked forecast"));
    events.push_back(makeEvent(d3, "07:30", 28, "Google Maps", true,  "Drive out of town"));
    events.push_back(makeEvent(d3, "09:10", 22, "Phone",       true,  "Catch-up call"));
    events.push_back(makeEvent(d3, "11:20", 16, "Camera",      true,  "Took morning photos"));
    events.push_back(makeEvent(d3, "13:05", 14, "Splitwise",   true,  "Shared lunch bill"));
    events.push_back(makeEvent(d3, "15:00", 25, "WhatsApp",    true,  "Shared trip photos"));
    events.push_back(makeEvent(d3, "17:45", 22, "Spotify",     true,  "Return drive music"));
    events.push_back(makeEvent(d3, "20:10", 18, "Photos",      true,  "Sorted highlights"));

    // Seed sample journal notes
    notes[today] = {today, "Good", "Solid morning routine and clean focus blocks", "Felt calmer keeping social checks to coffee breaks.", 180};
    notes[d1]    = {d1, "Tired", "Finished weekly planning", "Noticed late-night YouTube crept in; try parking phone outside bedroom.", 180};
    notes[d2]    = {d2, "Great", "Longest phone-free streak this week", "Silencing notifications really helped me stay in flow.", 180};
    notes[d3]    = {d3, "Good", "Great catch-up day with family", "Mostly used maps, camera, and calls — purposeful screen time.", 180};
}

ActivityEvent Simulator::generateLiveEvent(const std::string& date) {
    static std::mt19937 rng(static_cast<unsigned int>(std::time(nullptr)));
    struct Template {
        const char* app;
        int minDur;
        int maxDur;
        const char* note;
    };
    static const std::vector<Template> templates = {
        {"WhatsApp",    4, 14, "Auto-captured message check"},
        {"Notion",      8, 22, "Auto-captured note session"},
        {"Instagram",   6, 18, "Auto-captured feed scroll"},
        {"YouTube",    10, 26, "Auto-captured video session"},
        {"Gmail",       5, 12, "Auto-captured email triage"},
        {"Spotify",     8, 20, "Auto-captured music listening"},
        {"Strava",      6, 15, "Auto-captured activity check"},
        {"Kindle",     10, 25, "Auto-captured reading session"},
        {"Google Maps", 5, 16, "Auto-captured navigation"},
        {"Slack",       4, 14, "Auto-captured team reply"},
        {"Reddit",      7, 19, "Auto-captured thread reading"},
        {"Obsidian",   10, 24, "Auto-captured journaling"},
    };

    std::uniform_int_distribution<size_t> pick(0, templates.size() - 1);
    const auto& t = templates[pick(rng)];
    std::uniform_int_distribution<int> durDist(t.minDur, t.maxDur);

    std::time_t now = std::time(nullptr);
    std::tm localTm{};
#ifdef _WIN32
    localtime_s(&localTm, &now);
#else
    localtime_r(&now, &localTm);
#endif
    char timeBuf[8];
    std::snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", localTm.tm_hour, localTm.tm_min);

    return makeEvent(date, timeBuf, durDist(rng), t.app, true, t.note);
}

} // namespace dayline
