#include "analytics.hpp"
#include "categorizer.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace dayline {

std::vector<ActivityEvent> Analytics::eventsForDate(const std::vector<ActivityEvent>& allEvents,
                                                    const std::string& date) {
    std::vector<ActivityEvent> out;
    for (const auto& ev : allEvents) {
        if (ev.date == date) {
            out.push_back(ev);
        }
    }
    std::sort(out.begin(), out.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
        if (a.startTime != b.startTime) return a.startTime < b.startTime;
        return a.appName < b.appName;
    });
    return out;
}

std::vector<std::string> Analytics::availableDates(const std::vector<ActivityEvent>& allEvents) {
    std::set<std::string> dates;
    for (const auto& ev : allEvents) {
        dates.insert(ev.date);
    }
    return std::vector<std::string>(dates.begin(), dates.end());
}

std::string Analytics::focusLabel(int score) {
    if (score >= 85) return "Deep Focus";
    if (score >= 70) return "Balanced";
    if (score >= 50) return "Moderate";
    if (score >= 30) return "Distracted";
    return "Fragmented";
}

DailySummary Analytics::summarizeDay(const std::string& date,
                                     const std::vector<ActivityEvent>& dayEvents,
                                     int screenTimeGoalMin) {
    DailySummary s;
    s.date = date;

    if (dayEvents.empty()) {
        s.focusScore = 100;
        s.autoNarrative = "No phone activity logged for " + date
            + " yet. Sync your inbox (data/phone_inbox.csv), add an event, or press [r] to simulate a live phone session.";
        return s;
    }

    s.totalSessions = static_cast<int>(dayEvents.size());
    s.firstActivityTime = dayEvents.front().startTime;
    s.lastActivityTime = dayEvents.back().endTime();

    std::map<std::string, AppStat> appMap;
    std::vector<std::pair<int, int>> intervals;

    for (const auto& ev : dayEvents) {
        int dur = std::max(1, ev.durationMin);
        s.totalMinutes += dur;
        if (ev.isPickup) s.totalPickups += 1;

        s.categoryMinutes[ev.category] += dur;
        if (Categorizer::isProductive(ev.category)) s.productiveMinutes += dur;
        if (Categorizer::isDistracting(ev.category)) s.distractingMinutes += dur;

        if (dur > s.longestSessionMin) {
            s.longestSessionMin = dur;
            s.longestSessionApp = ev.appName;
        }

        std::string key = toLower(trim(ev.appName));
        auto& st = appMap[key];
        if (st.appName.empty()) {
            st.appName = ev.appName;
            st.category = ev.category;
        }
        st.totalMin += dur;
        st.sessions += 1;
        if (ev.isPickup) st.pickups += 1;

        // Distribute minutes across hourly buckets and track late-night usage
        int startMin = ev.startMinuteOfDay();
        int endMin = startMin + dur;
        intervals.push_back({startMin, endMin});

        for (int m = startMin; m < endMin; ++m) {
            int wrapped = m % (24 * 60);
            int hour = wrapped / 60;
            s.hourlyMinutes[hour] += 1;
            if (hour >= 22 || hour < 5) {
                s.lateNightMinutes += 1;
            }
        }
    }

    // Peak hour
    for (int h = 0; h < 24; ++h) {
        if (s.hourlyMinutes[h] > s.peakHourMinutes) {
            s.peakHourMinutes = s.hourlyMinutes[h];
            s.peakHour = h;
        }
    }

    // App stats sorted descending by duration
    for (const auto& kv : appMap) {
        s.appStats.push_back(kv.second);
    }
    std::sort(s.appStats.begin(), s.appStats.end(), [](const AppStat& a, const AppStat& b) {
        if (a.totalMin != b.totalMin) return a.totalMin > b.totalMin;
        return a.sessions > b.sessions;
    });
    if (!s.appStats.empty()) {
        s.topApp = s.appStats[0].appName;
        s.topAppMinutes = s.appStats[0].totalMin;
    }

    // Top category
    int bestCatMin = -1;
    for (const auto& kv : s.categoryMinutes) {
        if (kv.second > bestCatMin) {
            bestCatMin = kv.second;
            s.topCategory = categoryToString(kv.first);
        }
    }

    // Longest phone-free focus gap between waking hours (07:00 - 23:00)
    const int wakeStart = 7 * 60;
    const int wakeEnd = 23 * 60;
    std::sort(intervals.begin(), intervals.end());
    int cursor = wakeStart;
    int maxGap = 0;
    for (const auto& iv : intervals) {
        if (iv.second <= wakeStart || iv.first >= wakeEnd) continue;
        int clippedStart = std::max(iv.first, wakeStart);
        int clippedEnd = std::min(iv.second, wakeEnd);
        if (clippedStart > cursor) {
            maxGap = std::max(maxGap, clippedStart - cursor);
        }
        cursor = std::max(cursor, clippedEnd);
    }
    if (wakeEnd > cursor) {
        maxGap = std::max(maxGap, wakeEnd - cursor);
    }
    s.longestFocusMin = maxGap;

    // Focus Score (0..100)
    int score = 88;
    // Reward productive balance
    if (s.totalMinutes > 0) {
        double prodRatio = static_cast<double>(s.productiveMinutes) / s.totalMinutes;
        double distRatio = static_cast<double>(s.distractingMinutes) / s.totalMinutes;
        score += static_cast<int>(prodRatio * 18.0);
        score -= static_cast<int>(distRatio * 30.0);
    }
    // Penalize excessive pickups (> 12)
    if (s.totalPickups > 12) {
        score -= std::min(22, (s.totalPickups - 12));
    }
    // Penalize exceeding daily goal
    if (s.totalMinutes > screenTimeGoalMin) {
        int overMin = s.totalMinutes - screenTimeGoalMin;
        score -= std::min(25, overMin / 6);
    }
    // Penalize late-night usage
    if (s.lateNightMinutes > 15) {
        score -= std::min(15, (s.lateNightMinutes - 15) / 5);
    }
    // Reward long focus gap (>= 90m)
    if (s.longestFocusMin >= 90) {
        score += std::min(10, (s.longestFocusMin - 60) / 30);
    }
    s.focusScore = std::clamp(score, 0, 100);

    s.autoNarrative = buildAutoNarrative(s, screenTimeGoalMin);
    return s;
}

std::string Analytics::buildAutoNarrative(const DailySummary& s, int screenTimeGoalMin) {
    if (s.totalSessions == 0) {
        return "No phone activity logged yet.";
    }

    std::ostringstream oss;
    oss << "Your phone day ran from " << s.firstActivityTime << " to " << s.lastActivityTime
        << " with " << formatDuration(s.totalMinutes) << " total screen time across "
        << s.totalPickups << " pickup" << (s.totalPickups == 1 ? "" : "s") << ". ";

    if (s.totalMinutes <= screenTimeGoalMin) {
        oss << "You stayed within your " << formatDuration(screenTimeGoalMin)
            << " goal (" << formatDuration(screenTimeGoalMin - s.totalMinutes) << " to spare). ";
    } else {
        oss << "You went " << formatDuration(s.totalMinutes - screenTimeGoalMin)
            << " over your " << formatDuration(screenTimeGoalMin) << " target. ";
    }

    if (!s.topApp.empty()) {
        oss << s.topApp << " led the day (" << formatDuration(s.topAppMinutes)
            << "), and activity peaked around " << formatHour(s.peakHour)
            << " (" << formatDuration(s.peakHourMinutes) << "). ";
    }

    if (s.longestFocusMin >= 90) {
        oss << "Highlight: a strong " << formatDuration(s.longestFocusMin)
            << " phone-free focus stretch. ";
    } else if (s.longestFocusMin >= 45) {
        oss << "Your longest phone-free break was " << formatDuration(s.longestFocusMin) << ". ";
    }

    if (s.productiveMinutes > s.distractingMinutes) {
        oss << "Productive & health apps outweighed social/media time ("
            << formatDuration(s.productiveMinutes) << " vs "
            << formatDuration(s.distractingMinutes) << "). ";
    } else if (s.distractingMinutes > s.productiveMinutes + 20) {
        oss << "Social & media apps took the larger share ("
            << formatDuration(s.distractingMinutes) << " vs "
            << formatDuration(s.productiveMinutes) << " productive). ";
    }

    if (s.lateNightMinutes >= 20) {
        oss << "Heads up: " << formatDuration(s.lateNightMinutes)
            << " of late-night screen use (after 22:00).";
    } else if (s.lateNightMinutes == 0) {
        oss << "Clean wind-down with zero late-night scrolling.";
    }

    return oss.str();
}

} // namespace dayline
