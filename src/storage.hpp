#pragma once

#include "models.hpp"
#include <string>
#include <vector>
#include <map>

namespace dayline {

class Storage {
public:
    explicit Storage(const std::string& dataDir = "data", const std::string& reportsDir = "reports");

    const std::string& dataDir() const { return dataDir_; }
    const std::string& eventsPath() const { return eventsPath_; }
    const std::string& notesPath() const { return notesPath_; }
    const std::string& inboxPath() const { return inboxPath_; }
    const std::string& rulesPath() const { return rulesPath_; }
    const std::string& reportsDir() const { return reportsDir_; }

    void ensureDirectories() const;

    bool loadEvents(std::vector<ActivityEvent>& events) const;
    bool saveEvents(const std::vector<ActivityEvent>& events) const;

    bool loadNotes(std::map<std::string, JournalNote>& notes) const;
    bool saveNotes(const std::map<std::string, JournalNote>& notes) const;

    bool loadRules(std::map<std::string, Category>& rules) const;
    bool saveRules(const std::map<std::string, Category>& rules) const;

    // Imports new events from data/phone_inbox.csv, deduplicating against existing events.
    // Returns number of newly added events.
    int syncInbox(std::vector<ActivityEvent>& events) const;

    // Imports new events from raw CSV text, deduplicating against existing events.
    // Returns number of newly added events.
    int importCsvText(const std::string& csvText, std::vector<ActivityEvent>& events) const;

    // Writes a template header to inbox if missing
    void ensureInboxTemplate() const;

    // Exports a formatted Markdown daily journal report
    std::string exportMarkdownReport(const DailySummary& summary,
                                     const std::vector<ActivityEvent>& dayEvents,
                                     const JournalNote& note) const;

    // CSV helpers
    static std::vector<std::string> parseCsvLine(const std::string& line);
    static std::string escapeCsvField(const std::string& field);

private:
    std::string dataDir_;
    std::string reportsDir_;
    std::string eventsPath_;
    std::string notesPath_;
    std::string inboxPath_;
    std::string rulesPath_;

    static bool parseEventRow(const std::vector<std::string>& cols, ActivityEvent& out);
};

} // namespace dayline
