#pragma once

#include "models.hpp"
#include <vector>
#include <string>

namespace dayline {

class Analytics {
public:
    static std::vector<ActivityEvent> eventsForDate(const std::vector<ActivityEvent>& allEvents,
                                                    const std::string& date);

    static std::vector<std::string> availableDates(const std::vector<ActivityEvent>& allEvents);

    static DailySummary summarizeDay(const std::string& date,
                                     const std::vector<ActivityEvent>& dayEvents,
                                     int screenTimeGoalMin = 180);

    static std::string buildAutoNarrative(const DailySummary& s, int screenTimeGoalMin);

    static std::string focusLabel(int score);
};

} // namespace dayline
