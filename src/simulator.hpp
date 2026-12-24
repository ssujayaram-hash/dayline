#pragma once

#include "models.hpp"
#include <vector>
#include <map>
#include <string>

namespace dayline {

class Simulator {
public:
    // Generates 4 realistic days of phone activity ending on todayDate()
    static void seedSampleData(std::vector<ActivityEvent>& events,
                               std::map<std::string, JournalNote>& notes);

    // Generates one realistic live activity event for the given date
    static ActivityEvent generateLiveEvent(const std::string& date);
};

} // namespace dayline
