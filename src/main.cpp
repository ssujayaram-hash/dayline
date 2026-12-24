#include "analytics.hpp"
#include "categorizer.hpp"
#include "models.hpp"
#include "server.hpp"
#include "storage.hpp"
#include "ui.hpp"

#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace dayline;

namespace {

void printHelp() {
    std::cout << "Dayline — Automatic Daily Phone Activity Journal (C++17)\n\n"
              << "Dayline only starts when you run an explicit command.\n\n"
              << "Usage:\n"
              << "  dayline start [options]       Start the interactive web app (http://localhost:<port>)\n"
              << "  dayline tui [options]         Start the interactive terminal dashboard\n"
              << "  dayline sync [options]        Import new rows from data/phone_inbox.csv and exit\n"
              << "  dayline summary [options]     Print daily journal summary and exit\n"
              << "  dayline export [options]      Export Markdown daily journal report and exit\n\n"
              << "Flags (also accepted directly):\n"
              << "  --web                         Same as 'start'\n"
              << "  --tui                         Same as 'tui'\n"
              << "  --port <num>                  Port for web server (default: 8080)\n"
              << "  --date YYYY-MM-DD             Active date (default: today)\n"
              << "  --watch                       Enable live inbox auto-watch (with tui)\n"
              << "  --data-dir <path>             Custom data directory (default: data)\n"
              << "  --help                        Show this help message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printHelp();
        return 0;
    }

    std::string dataDir = "data";
    std::string reportsDir = "reports";
    std::string activeDate = todayDate();
    bool startWatch = false;
    bool modeWeb = false;
    bool modeTui = false;
    bool modeSyncOnly = false;
    bool modeSummary = false;
    bool modeExport = false;
    int webPort = 8080;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h" || arg == "help") {
            printHelp();
            return 0;
        } else if (arg == "start" || arg == "--web") {
            modeWeb = true;
        } else if (arg == "tui" || arg == "--tui") {
            modeTui = true;
        } else if (arg == "sync" || arg == "--sync") {
            modeSyncOnly = true;
        } else if (arg == "summary" || arg == "--summary") {
            modeSummary = true;
        } else if (arg == "export" || arg == "--export") {
            modeExport = true;
        } else if (arg == "--watch") {
            startWatch = true;
        } else if (arg == "--port" && i + 1 < argc) {
            try {
                webPort = std::stoi(argv[++i]);
                if (webPort < 1 || webPort > 65535) webPort = 8080;
            } catch (...) {
                webPort = 8080;
            }
        } else if (arg == "--date" && i + 1 < argc) {
            std::string d = argv[++i];
            if (!isValidDate(d)) {
                std::cerr << "Error: invalid date '" << d << "' (expected YYYY-MM-DD)\n";
                return 1;
            }
            activeDate = d;
        } else if (arg == "--data-dir" && i + 1 < argc) {
            dataDir = argv[++i];
        } else {
            std::cerr << "Unknown command or option: " << arg << "\n\n";
            printHelp();
            return 1;
        }
    }

    if (!modeWeb && !modeTui && !modeSyncOnly && !modeSummary && !modeExport) {
        printHelp();
        return 0;
    }

    Storage storage(dataDir, reportsDir);
    storage.ensureDirectories();
    storage.ensureInboxTemplate();

    // Load custom category rules (if any) before reading/importing events
    std::map<std::string, Category> rules;
    storage.loadRules(rules);
    Categorizer::setCustomRules(rules);

    // Load real user data only (no sample data auto-seeding)
    std::vector<ActivityEvent> events;
    std::map<std::string, JournalNote> notes;
    storage.loadEvents(events);
    storage.loadNotes(notes);

    if (modeSyncOnly) {
        int synced = storage.syncInbox(events);
        std::cout << "Inbox sync complete: " << synced << " new event(s) added.\n";
        return 0;
    }

    auto dayEvents = Analytics::eventsForDate(events, activeDate);
    JournalNote note;
    auto it = notes.find(activeDate);
    if (it != notes.end()) {
        note = it->second;
    } else {
        note.date = activeDate;
        note.mood = "Good";
        note.screenTimeGoalMin = 180;
    }
    auto summary = Analytics::summarizeDay(activeDate, dayEvents, note.screenTimeGoalMin);

    if (modeExport) {
        std::string path = storage.exportMarkdownReport(summary, dayEvents, note);
        if (path.empty()) {
            std::cerr << "Error: could not write report.\n";
            return 1;
        }
        std::cout << "Exported daily journal report: " << path << "\n";
        if (!modeSummary && !modeWeb && !modeTui) return 0;
    }

    if (modeSummary) {
        DaylineUI::printSummary(summary, note, dayEvents, false);
        return 0;
    }

    if (modeWeb) {
        WebServer server(storage, events, notes, webPort);
        return server.serve() ? 0 : 1;
    }

    if (modeTui) {
        DaylineUI ui(storage, events, notes, activeDate, startWatch);
        ui.run();
        return 0;
    }

    return 0;
}
