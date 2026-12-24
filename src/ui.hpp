#pragma once

#include "models.hpp"
#include "storage.hpp"
#include <map>
#include <string>
#include <vector>

namespace dayline {

enum class Tab {
    Overview = 0,
    Timeline = 1,
    Insights = 2,
    Journal = 3,
    Sync = 4
};

class DaylineUI {
public:
    DaylineUI(Storage& storage,
              std::vector<ActivityEvent>& events,
              std::map<std::string, JournalNote>& notes,
              const std::string& initialDate,
              bool startWatchMode = false);

    // Starts the interactive full-screen terminal UI loop
    void run();

    // Renders a clean non-interactive summary to stdout (for --summary)
    static void printSummary(const DailySummary& summary,
                             const JournalNote& note,
                             const std::vector<ActivityEvent>& dayEvents,
                             bool useColor = true);

private:
    Storage& storage_;
    std::vector<ActivityEvent>& events_;
    std::map<std::string, JournalNote>& notes_;

    std::string activeDate_;
    Tab activeTab_ = Tab::Overview;
    bool watchMode_ = false;
    bool running_ = true;

    // Timeline view state
    int timelineSelected_ = 0;
    int timelineScroll_ = 0;
    int filterCategoryIdx_ = -1; // -1 = All
    std::string searchQuery_;

    // Status toast message
    std::string statusMsg_;
    int statusTicks_ = 0;

    // Terminal helpers
    void setupConsole();
    void restoreConsole();
    void clearScreen() const;
    int readKeyTimeout(int timeoutMs) const;
    std::string promptLine(const std::string& label, const std::string& defaultVal = "") const;

    // Rendering
    void render();
    void renderHeader(const DailySummary& summary) const;
    void renderTabs() const;
    void renderOverview(const DailySummary& summary, const JournalNote& note) const;
    void renderTimeline(const std::vector<ActivityEvent>& filtered) const;
    void renderInsights(const DailySummary& summary) const;
    void renderJournal(const DailySummary& summary, const JournalNote& note) const;
    void renderSync(const DailySummary& summary) const;
    void renderFooter() const;

    // Data helpers
    JournalNote& ensureNote(const std::string& date);
    std::vector<ActivityEvent> filteredDayEvents() const;
    void setStatus(const std::string& msg);
    void shiftActiveDate(int deltaDays);
    void handleAddEvent();
    void handleExport(const DailySummary& summary,
                      const std::vector<ActivityEvent>& dayEvents,
                      const JournalNote& note);
};

} // namespace dayline
