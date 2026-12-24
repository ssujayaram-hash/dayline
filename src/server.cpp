#include "server.hpp"
#include "analytics.hpp"
#include "categorizer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketType = SOCKET;
static constexpr SocketType kInvalidSocket = INVALID_SOCKET;
static inline void closeSocket(SocketType s) { closesocket(s); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketType = int;
static constexpr SocketType kInvalidSocket = -1;
static inline void closeSocket(SocketType s) { close(s); }
#endif

namespace dayline {

std::string WebServer::jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

std::string WebServer::urlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size()) {
            int val = 0;
            std::istringstream iss(s.substr(i + 1, 2));
            if (iss >> std::hex >> val) {
                out.push_back(static_cast<char>(val));
                i += 2;
            } else {
                out.push_back(s[i]);
            }
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::map<std::string, std::string> WebServer::parseQuery(const std::string& query) {
    std::map<std::string, std::string> params;
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        std::string pair = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            params[urlDecode(pair.substr(0, eq))] = urlDecode(pair.substr(eq + 1));
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return params;
}

std::string WebServer::extractJsonString(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return "";
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return "";
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size() || json[pos] != '"') return "";
    ++pos;
    std::string out;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') break;
        if (c == '\\' && pos < json.size()) {
            char next = json[pos++];
            switch (next) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(next); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

int WebServer::extractJsonInt(const std::string& json, const std::string& key, int defaultVal) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return defaultVal;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return defaultVal;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    bool neg = false;
    if (pos < json.size() && json[pos] == '-') {
        neg = true;
        ++pos;
    }
    std::string num;
    while (pos < json.size() && std::isdigit(static_cast<unsigned char>(json[pos]))) {
        num.push_back(json[pos++]);
    }
    if (num.empty()) return defaultVal;
    try {
        int val = std::stoi(num);
        return neg ? -val : val;
    } catch (...) {
        return defaultVal;
    }
}

bool WebServer::extractJsonBool(const std::string& json, const std::string& key, bool defaultVal) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return defaultVal;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return defaultVal;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (json.compare(pos, 4, "true") == 0) return true;
    if (json.compare(pos, 5, "false") == 0) return false;
    return defaultVal;
}

WebServer::WebServer(Storage& storage,
                     std::vector<ActivityEvent>& events,
                     std::map<std::string, JournalNote>& notes,
                     int port)
    : storage_(storage), events_(events), notes_(notes), port_(port) {}

JournalNote& WebServer::ensureNote(const std::string& date) {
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

void WebServer::sortAndSaveEvents() {
    std::sort(events_.begin(), events_.end(), [](const ActivityEvent& a, const ActivityEvent& b) {
        if (a.date != b.date) return a.date < b.date;
        if (a.startTime != b.startTime) return a.startTime < b.startTime;
        return a.appName < b.appName;
    });
    storage_.saveEvents(events_);
}

std::string WebServer::httpResponse(int statusCode,
                                    const std::string& statusText,
                                    const std::string& contentType,
                                    const std::string& body) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << statusCode << " " << statusText << "\r\n"
        << "Content-Type: " << contentType << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Access-Control-Allow-Origin: *\r\n"
        << "Access-Control-Allow-Methods: GET, POST, DELETE, OPTIONS\r\n"
        << "Access-Control-Allow-Headers: Content-Type\r\n"
        << "Connection: close\r\n\r\n"
        << body;
    return oss.str();
}

std::string WebServer::buildStateJson(const std::string& date) {
    auto dayEvents = Analytics::eventsForDate(events_, date);
    auto& note = ensureNote(date);
    auto s = Analytics::summarizeDay(date, dayEvents, note.screenTimeGoalMin);

    std::ostringstream oss;
    oss << "{";
    oss << "\"date\":\"" << jsonEscape(date) << "\",";
    oss << "\"today\":\"" << jsonEscape(todayDate()) << "\",";
    oss << "\"totalEventsCount\":" << events_.size() << ",";
    oss << "\"inboxPath\":\"" << jsonEscape(storage_.inboxPath()) << "\",";
    oss << "\"rulesPath\":\"" << jsonEscape(storage_.rulesPath()) << "\",";

    // Tracker state
    long long elapsedSec = 0;
    if (trackerActive_) {
        elapsedSec = static_cast<long long>(std::difftime(std::time(nullptr), trackerStartEpoch_));
        if (elapsedSec < 0) elapsedSec = 0;
    }
    oss << "\"tracker\":{";
    oss << "\"active\":" << (trackerActive_ ? "true" : "false") << ",";
    oss << "\"appName\":\"" << jsonEscape(trackerAppName_) << "\",";
    oss << "\"startDate\":\"" << jsonEscape(trackerStartDate_) << "\",";
    oss << "\"startTime\":\"" << jsonEscape(trackerStartTime_) << "\",";
    oss << "\"note\":\"" << jsonEscape(trackerNote_) << "\",";
    oss << "\"elapsedSeconds\":" << elapsedSec << "},";

    // Custom category rules
    oss << "\"rules\":[";
    const auto& rules = Categorizer::getCustomRules();
    bool firstRule = true;
    for (const auto& kv : rules) {
        if (!firstRule) oss << ",";
        firstRule = false;
        oss << "{\"pattern\":\"" << jsonEscape(kv.first)
            << "\",\"category\":\"" << jsonEscape(categoryToString(kv.second)) << "\"}";
    }
    oss << "],";

    // Summary
    oss << "\"summary\":{";
    oss << "\"totalMinutes\":" << s.totalMinutes << ",";
    oss << "\"totalSessions\":" << s.totalSessions << ",";
    oss << "\"totalPickups\":" << s.totalPickups << ",";
    oss << "\"longestFocusMin\":" << s.longestFocusMin << ",";
    oss << "\"longestSessionMin\":" << s.longestSessionMin << ",";
    oss << "\"longestSessionApp\":\"" << jsonEscape(s.longestSessionApp) << "\",";
    oss << "\"firstActivityTime\":\"" << jsonEscape(s.firstActivityTime) << "\",";
    oss << "\"lastActivityTime\":\"" << jsonEscape(s.lastActivityTime) << "\",";
    oss << "\"lateNightMinutes\":" << s.lateNightMinutes << ",";
    oss << "\"peakHour\":" << s.peakHour << ",";
    oss << "\"peakHourMinutes\":" << s.peakHourMinutes << ",";
    oss << "\"focusScore\":" << s.focusScore << ",";
    oss << "\"focusLabel\":\"" << jsonEscape(Analytics::focusLabel(s.focusScore)) << "\",";
    oss << "\"topApp\":\"" << jsonEscape(s.topApp) << "\",";
    oss << "\"topAppMinutes\":" << s.topAppMinutes << ",";
    oss << "\"productiveMinutes\":" << s.productiveMinutes << ",";
    oss << "\"distractingMinutes\":" << s.distractingMinutes << ",";
    oss << "\"autoNarrative\":\"" << jsonEscape(s.autoNarrative) << "\",";

    oss << "\"hourlyMinutes\":[";
    for (int h = 0; h < 24; ++h) {
        if (h > 0) oss << ",";
        oss << s.hourlyMinutes[h];
    }
    oss << "],";

    oss << "\"categories\":[";
    std::vector<std::pair<Category, int>> cats(s.categoryMinutes.begin(), s.categoryMinutes.end());
    std::sort(cats.begin(), cats.end(), [](const auto& a, const auto& b) {
        return a.second > b.second;
    });
    for (size_t i = 0; i < cats.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"name\":\"" << jsonEscape(categoryToString(cats[i].first))
            << "\",\"minutes\":" << cats[i].second << "}";
    }
    oss << "],";

    oss << "\"apps\":[";
    for (size_t i = 0; i < s.appStats.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& st = s.appStats[i];
        oss << "{\"name\":\"" << jsonEscape(st.appName)
            << "\",\"category\":\"" << jsonEscape(categoryToString(st.category))
            << "\",\"minutes\":" << st.totalMin
            << ",\"sessions\":" << st.sessions
            << ",\"pickups\":" << st.pickups << "}";
    }
    oss << "]},";

    // Note
    oss << "\"note\":{";
    oss << "\"mood\":\"" << jsonEscape(note.mood) << "\",";
    oss << "\"highlight\":\"" << jsonEscape(note.highlight) << "\",";
    oss << "\"reflection\":\"" << jsonEscape(note.reflection) << "\",";
    oss << "\"screenTimeGoalMin\":" << note.screenTimeGoalMin << "},";

    // Events
    oss << "\"events\":[";
    for (size_t i = 0; i < dayEvents.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& ev = dayEvents[i];
        oss << "{\"id\":\"" << jsonEscape(ev.computeKey())
            << "\",\"date\":\"" << jsonEscape(ev.date)
            << "\",\"startTime\":\"" << jsonEscape(ev.startTime)
            << "\",\"endTime\":\"" << jsonEscape(ev.endTime())
            << "\",\"durationMin\":" << ev.durationMin
            << ",\"appName\":\"" << jsonEscape(ev.appName)
            << "\",\"category\":\"" << jsonEscape(categoryToString(ev.category))
            << "\",\"isPickup\":" << (ev.isPickup ? "true" : "false")
            << ",\"note\":\"" << jsonEscape(ev.note) << "\"}";
    }
    oss << "],";

    // 7-day trend
    oss << "\"trend\":[";
    for (int d = -6; d <= 0; ++d) {
        if (d > -6) oss << ",";
        std::string dt = shiftDate(date, d);
        auto evs = Analytics::eventsForDate(events_, dt);
        int mins = 0;
        for (const auto& ev : evs) mins += ev.durationMin;
        oss << "{\"date\":\"" << jsonEscape(dt) << "\",\"minutes\":" << mins << "}";
    }
    oss << "]}";
    return oss.str();
}

std::string WebServer::handleRequest(const HttpRequest& req) {
    if (req.method == "OPTIONS") {
        return httpResponse(204, "No Content", "text/plain", "");
    }

    auto params = parseQuery(req.query);
    std::string activeDate = todayDate();
    if (params.count("date") && isValidDate(params["date"])) {
        activeDate = params["date"];
    }

    if (req.method == "GET" && (req.path == "/" || req.path == "/index.html")) {
        return httpResponse(200, "OK", "text/html; charset=utf-8", indexHtml());
    }

    if (req.method == "GET" && req.path == "/manifest.json") {
        std::string manifest = R"JSON({
  "name": "Dayline — Phone Activity Journal",
  "short_name": "Dayline",
  "start_url": "/",
  "display": "standalone",
  "background_color": "#0b1020",
  "theme_color": "#0b1020",
  "description": "Automatic daily phone activity journal powered by C++17",
  "icons": [
    {
      "src": "/icon.svg",
      "sizes": "any",
      "type": "image/svg+xml",
      "purpose": "any maskable"
    }
  ]
})JSON";
        return httpResponse(200, "OK", "application/manifest+json; charset=utf-8", manifest);
    }

    if (req.method == "GET" && req.path == "/icon.svg") {
        std::string svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 192 192">
  <defs>
    <linearGradient id="g" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#38bdf8"/>
      <stop offset="100%" stop-color="#34d399"/>
    </linearGradient>
  </defs>
  <rect width="192" height="192" rx="44" fill="#0b1020"/>
  <rect x="20" y="20" width="152" height="152" rx="34" fill="url(#g)"/>
  <text x="96" y="128" font-family="Segoe UI, Arial, sans-serif" font-size="96" font-weight="800" text-anchor="middle" fill="#081020">D</text>
</svg>)SVG";
        return httpResponse(200, "OK", "image/svg+xml", svg);
    }

    if (req.method == "GET" && req.path == "/download/events.csv") {
        std::ostringstream csv;
        csv << "date,start_time,duration_min,app_name,category,pickup,note\n";
        for (const auto& ev : events_) {
            csv << Storage::escapeCsvField(ev.date) << ','
                << Storage::escapeCsvField(ev.startTime) << ','
                << ev.durationMin << ','
                << Storage::escapeCsvField(ev.appName) << ','
                << Storage::escapeCsvField(categoryToString(ev.category)) << ','
                << (ev.isPickup ? "1" : "0") << ','
                << Storage::escapeCsvField(ev.note) << '\n';
        }
        std::string body = csv.str();
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\n"
            << "Content-Type: text/csv; charset=utf-8\r\n"
            << "Content-Disposition: attachment; filename=\"dayline-events.csv\"\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Connection: close\r\n\r\n"
            << body;
        return oss.str();
    }

    if (req.method == "GET" && req.path == "/download/report.md") {
        auto dayEvents = Analytics::eventsForDate(events_, activeDate);
        auto& note = ensureNote(activeDate);
        auto s = Analytics::summarizeDay(activeDate, dayEvents, note.screenTimeGoalMin);
        std::ostringstream md;
        md << "# Dayline Daily Journal — " << s.date << "\n\n"
           << "- **Total Screen Time:** " << formatDuration(s.totalMinutes) << "\n"
           << "- **Daily Goal:** " << formatDuration(note.screenTimeGoalMin) << "\n"
           << "- **Focus Score:** " << s.focusScore << "/100\n"
           << "- **Pickups:** " << s.totalPickups << "\n\n"
           << "## Auto-Generated Journal\n" << s.autoNarrative << "\n\n"
           << "## Reflection\n- **Mood:** " << note.mood << "\n"
           << "- **Highlight:** " << note.highlight << "\n"
           << "- **Note:** " << note.reflection << "\n\n"
           << "## Timeline\n";
        for (const auto& ev : dayEvents) {
            md << "- `" << ev.startTime << "–" << ev.endTime() << "` **" << ev.appName
               << "** (" << categoryToString(ev.category) << ", " << formatDuration(ev.durationMin) << ")";
            if (!ev.note.empty()) md << " — " << ev.note;
            md << "\n";
        }
        std::string body = md.str();
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\n"
            << "Content-Type: text/markdown; charset=utf-8\r\n"
            << "Content-Disposition: attachment; filename=\"dayline-" << activeDate << ".md\"\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Connection: close\r\n\r\n"
            << body;
        return oss.str();
    }

    if (req.method == "GET" && req.path == "/api/state") {
        return httpResponse(200, "OK", "application/json; charset=utf-8", buildStateJson(activeDate));
    }

    // Feature: Live Start/Stop Session Tracker
    if (req.method == "POST" && req.path == "/api/tracker/start") {
        std::string appName = trim(extractJsonString(req.body, "appName"));
        std::string note = trim(extractJsonString(req.body, "note"));
        if (appName.empty()) {
            return httpResponse(400, "Bad Request", "application/json; charset=utf-8",
                                "{\"ok\":false,\"error\":\"Enter an app name before starting the tracker.\"}");
        }
        std::time_t now = std::time(nullptr);
        std::tm localTm{};
#ifdef _WIN32
        localtime_s(&localTm, &now);
#else
        localtime_r(&now, &localTm);
#endif
        char tBuf[8];
        std::snprintf(tBuf, sizeof(tBuf), "%02d:%02d", localTm.tm_hour, localTm.tm_min);
        trackerActive_ = true;
        trackerStartEpoch_ = now;
        trackerStartDate_ = todayDate();
        trackerStartTime_ = tBuf;
        trackerAppName_ = appName;
        trackerNote_ = note;

        std::ostringstream oss;
        oss << "{\"ok\":true,\"message\":\"Tracking started for " << jsonEscape(appName)
            << " at " << trackerStartTime_ << "\",\"state\":" << buildStateJson(trackerStartDate_) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    if (req.method == "POST" && req.path == "/api/tracker/stop") {
        if (!trackerActive_) {
            return httpResponse(400, "Bad Request", "application/json; charset=utf-8",
                                "{\"ok\":false,\"error\":\"No active tracker session.\"}");
        }
        long long elapsedSec = static_cast<long long>(std::difftime(std::time(nullptr), trackerStartEpoch_));
        int durMin = std::max(1, static_cast<int>((elapsedSec + 59) / 60));

        ActivityEvent ev;
        ev.date = trackerStartDate_;
        ev.startTime = trackerStartTime_;
        ev.durationMin = durMin;
        ev.appName = trackerAppName_;
        ev.category = Categorizer::categorize(trackerAppName_);
        ev.isPickup = true;
        ev.note = trackerNote_.empty() ? "Tracked live session" : trackerNote_;
        ev.id = ev.computeKey();

        trackerActive_ = false;
        trackerStartEpoch_ = 0;

        events_.push_back(ev);
        sortAndSaveEvents();

        std::ostringstream oss;
        oss << "{\"ok\":true,\"message\":\"Saved tracked session: " << jsonEscape(ev.appName)
            << " (" << formatDuration(ev.durationMin) << ")\",\"state\":" << buildStateJson(ev.date) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    // Feature: Custom Category Rules
    if (req.method == "POST" && req.path == "/api/rules") {
        std::string pattern = toLower(trim(extractJsonString(req.body, "pattern")));
        std::string catStr = trim(extractJsonString(req.body, "category"));
        if (pattern.empty()) {
            return httpResponse(400, "Bad Request", "application/json; charset=utf-8",
                                "{\"ok\":false,\"error\":\"App name pattern cannot be empty.\"}");
        }
        Category cat = categoryFromString(catStr);
        Categorizer::addCustomRule(pattern, cat);
        storage_.saveRules(Categorizer::getCustomRules());

        // Retroactively apply updated rules to existing events
        int updated = 0;
        for (auto& ev : events_) {
            Category nextCat = Categorizer::categorize(ev.appName);
            if (nextCat != ev.category) {
                ev.category = nextCat;
                ++updated;
            }
        }
        if (updated > 0) sortAndSaveEvents();

        std::ostringstream oss;
        oss << "{\"ok\":true,\"updated\":" << updated
            << ",\"message\":\"Rule saved: " << jsonEscape(pattern) << " → " << jsonEscape(categoryToString(cat))
            << " (" << updated << " event(s) updated)\",\"state\":" << buildStateJson(activeDate) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    if (req.method == "DELETE" && req.path == "/api/rules") {
        std::string pattern = toLower(trim(extractJsonString(req.body, "pattern")));
        if (pattern.empty() && params.count("pattern")) {
            pattern = toLower(trim(params["pattern"]));
        }
        if (!Categorizer::removeCustomRule(pattern)) {
            return httpResponse(404, "Not Found", "application/json; charset=utf-8",
                                "{\"ok\":false,\"error\":\"Rule not found.\"}");
        }
        storage_.saveRules(Categorizer::getCustomRules());
        std::ostringstream oss;
        oss << "{\"ok\":true,\"message\":\"Removed rule: " << jsonEscape(pattern)
            << "\",\"state\":" << buildStateJson(activeDate) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    // Feature: Bulk CSV Import & Inbox Sync
    if (req.method == "POST" && req.path == "/api/import") {
        std::string csvText = extractJsonString(req.body, "csv");
        int added = storage_.importCsvText(csvText, events_);
        std::ostringstream oss;
        oss << "{\"ok\":true,\"added\":" << added
            << ",\"message\":\"Imported " << added << " new session(s) from CSV.\""
            << ",\"state\":" << buildStateJson(activeDate) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    if (req.method == "POST" && req.path == "/api/sync") {
        int added = storage_.syncInbox(events_);
        std::ostringstream oss;
        oss << "{\"ok\":true,\"added\":" << added
            << ",\"message\":\"" << (added > 0 ? ("Synced " + std::to_string(added) + " new event(s) from inbox.") : "Inbox is up to date (0 new events).")
            << "\",\"state\":" << buildStateJson(activeDate) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    // Feature: Manual Activity Logger
    if (req.method == "POST" && req.path == "/api/events") {
        std::string date = extractJsonString(req.body, "date");
        std::string startTime = extractJsonString(req.body, "startTime");
        std::string appName = trim(extractJsonString(req.body, "appName"));
        std::string catStr = trim(extractJsonString(req.body, "category"));
        std::string note = trim(extractJsonString(req.body, "note"));
        int dur = extractJsonInt(req.body, "durationMin", 15);
        bool isPickup = extractJsonBool(req.body, "isPickup", true);

        if (!isValidDate(date) || !isValidTime(startTime) || appName.empty() || dur < 1 || dur > 1440) {
            return httpResponse(400, "Bad Request", "application/json; charset=utf-8",
                                "{\"ok\":false,\"error\":\"Invalid date, time, app name, or duration.\"}");
        }

        ActivityEvent ev;
        ev.date = date;
        ev.startTime = startTime;
        ev.durationMin = dur;
        ev.appName = appName;
        if (!catStr.empty()) {
            Category parsed = categoryFromString(catStr);
            ev.category = (parsed == Category::Other && toLower(catStr) != "other")
                ? Categorizer::categorize(appName) : parsed;
        } else {
            ev.category = Categorizer::categorize(appName);
        }
        ev.isPickup = isPickup;
        ev.note = note;
        ev.id = ev.computeKey();

        events_.push_back(ev);
        sortAndSaveEvents();
        std::ostringstream oss;
        oss << "{\"ok\":true,\"message\":\"Logged " << jsonEscape(ev.appName)
            << " (" << formatDuration(ev.durationMin) << ").\",\"state\":" << buildStateJson(date) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    if (req.method == "DELETE" && req.path == "/api/events") {
        std::string targetId = extractJsonString(req.body, "id");
        if (targetId.empty() && params.count("id")) {
            targetId = params["id"];
        }
        auto it = std::find_if(events_.begin(), events_.end(), [&](const ActivityEvent& e) {
            return e.computeKey() == targetId;
        });
        if (it == events_.end()) {
            return httpResponse(404, "Not Found", "application/json; charset=utf-8",
                                "{\"ok\":false,\"error\":\"Event not found.\"}");
        }
        std::string date = it->date;
        std::string app = it->appName;
        events_.erase(it);
        storage_.saveEvents(events_);
        std::ostringstream oss;
        oss << "{\"ok\":true,\"message\":\"Deleted session: " << jsonEscape(app)
            << "\",\"state\":" << buildStateJson(date) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    // Feature: Daily Journal Reflection & Goal
    if (req.method == "POST" && req.path == "/api/note") {
        std::string date = extractJsonString(req.body, "date");
        if (!isValidDate(date)) date = activeDate;
        auto& note = ensureNote(date);
        std::string mood = trim(extractJsonString(req.body, "mood"));
        if (!mood.empty()) note.mood = mood;
        note.highlight = extractJsonString(req.body, "highlight");
        note.reflection = extractJsonString(req.body, "reflection");
        int goal = extractJsonInt(req.body, "screenTimeGoalMin", note.screenTimeGoalMin);
        note.screenTimeGoalMin = std::clamp(goal, 30, 720);
        storage_.saveNotes(notes_);
        std::ostringstream oss;
        oss << "{\"ok\":true,\"message\":\"Journal saved.\",\"state\":" << buildStateJson(date) << "}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    // Feature: Markdown Report Export
    if (req.method == "POST" && req.path == "/api/export") {
        std::string date = extractJsonString(req.body, "date");
        if (!isValidDate(date)) date = activeDate;
        auto dayEvents = Analytics::eventsForDate(events_, date);
        auto& note = ensureNote(date);
        auto summary = Analytics::summarizeDay(date, dayEvents, note.screenTimeGoalMin);
        std::string path = storage_.exportMarkdownReport(summary, dayEvents, note);
        std::ostringstream oss;
        oss << "{\"ok\":" << (path.empty() ? "false" : "true")
            << ",\"path\":\"" << jsonEscape(path)
            << "\",\"message\":\"" << (path.empty() ? "Failed to export report." : ("Exported " + jsonEscape(path)))
            << "\"}";
        return httpResponse(200, "OK", "application/json; charset=utf-8", oss.str());
    }

    return httpResponse(404, "Not Found", "application/json; charset=utf-8",
                        "{\"ok\":false,\"error\":\"Not found\"}");
}

bool WebServer::serve() {
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "Error: WSAStartup failed.\n";
        return false;
    }
#endif

    SocketType serverFd = socket(AF_INET, SOCK_STREAM, 0);
    if (serverFd == kInvalidSocket) {
        std::cerr << "Error: failed to create socket.\n";
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }

    int opt = 1;
    setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<unsigned short>(port_));

    if (bind(serverFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::cerr << "Error: could not bind to port " << port_ << "\n";
        closeSocket(serverFd);
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }

    if (listen(serverFd, 16) != 0) {
        std::cerr << "Error: listen failed.\n";
        closeSocket(serverFd);
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }

    std::cout << "Dayline web UI running at http://localhost:" << port_ << "\n"
              << "Press Ctrl+C to stop.\n" << std::flush;

    while (true) {
        SocketType clientFd = accept(serverFd, nullptr, nullptr);
        if (clientFd == kInvalidSocket) continue;

        std::string raw;
        char buf[4096];
        size_t contentLength = 0;
        size_t headerEnd = std::string::npos;

        while (true) {
            int n = recv(clientFd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            raw.append(buf, n);
            if (headerEnd == std::string::npos) {
                headerEnd = raw.find("\r\n\r\n");
                if (headerEnd != std::string::npos) {
                    std::string lowerHdr = toLower(raw.substr(0, headerEnd));
                    size_t clPos = lowerHdr.find("content-length:");
                    if (clPos != std::string::npos) {
                        size_t valStart = clPos + 15;
                        size_t lineEnd = lowerHdr.find("\r\n", valStart);
                        std::string numStr = trim(lowerHdr.substr(valStart,
                            lineEnd == std::string::npos ? std::string::npos : lineEnd - valStart));
                        try {
                            contentLength = static_cast<size_t>(std::stoul(numStr));
                        } catch (...) {
                            contentLength = 0;
                        }
                    }
                }
            }
            if (headerEnd != std::string::npos && raw.size() >= headerEnd + 4 + contentLength) {
                break;
            }
            if (raw.size() > 1024 * 1024) break;
        }

        if (!raw.empty()) {
            HttpRequest req;
            size_t firstLineEnd = raw.find("\r\n");
            if (firstLineEnd != std::string::npos) {
                std::istringstream lineStream(raw.substr(0, firstLineEnd));
                std::string target;
                lineStream >> req.method >> target;
                size_t qPos = target.find('?');
                if (qPos != std::string::npos) {
                    req.path = target.substr(0, qPos);
                    req.query = target.substr(qPos + 1);
                } else {
                    req.path = target;
                }
                if (headerEnd != std::string::npos) {
                    req.body = raw.substr(headerEnd + 4);
                }
                std::string resp = handleRequest(req);
                size_t sent = 0;
                while (sent < resp.size()) {
                    int n = send(clientFd, resp.data() + sent, static_cast<int>(resp.size() - sent), 0);
                    if (n <= 0) break;
                    sent += static_cast<size_t>(n);
                }
            }
        }
        closeSocket(clientFd);
    }

    closeSocket(serverFd);
#ifdef _WIN32
    WSACleanup();
#endif
    return true;
}

const char* WebServer::indexHtml() {
    return R"DAYLINE_HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<meta name="theme-color" content="#0b1020" />
<meta name="apple-mobile-web-app-capable" content="yes" />
<meta name="apple-mobile-web-app-title" content="Dayline" />
<link rel="manifest" href="/manifest.json" />
<link rel="icon" type="image/svg+xml" href="/icon.svg" />
<link rel="apple-touch-icon" href="/icon.svg" />
<title>Dayline — Phone Activity Journal</title>
<style>
  :root {
    --bg: #0b1020; --surface: #12192e; --surface-2: #18213d;
    --border: #263155; --text: #eef2ff; --muted: #93a1c7;
    --accent: #38bdf8; --green: #34d399; --amber: #fbbf24;
    --pink: #e879f9; --red: #fb7185; --blue: #60a5fa;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
    background: radial-gradient(circle at top right, #162244, var(--bg) 52%);
    color: var(--text); min-height: 100vh;
  }
  .wrap { max-width: 1100px; margin: 0 auto; padding: 20px 18px 48px; }
  header {
    display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between;
    gap: 12px; padding: 14px 18px; background: rgba(18,25,46,.92); border: 1px solid var(--border);
    border-radius: 14px;
  }
  .brand { display: flex; align-items: center; gap: 10px; }
  .logo {
    width: 34px; height: 34px; border-radius: 10px;
    background: linear-gradient(135deg, #38bdf8, #34d399);
    display: grid; place-items: center; color: #081020; font-weight: 800; font-size: 16px;
  }
  .brand h1 { margin: 0; font-size: 18px; }
  .brand small { color: var(--muted); font-size: 12px; }
  .controls { display: flex; flex-wrap: wrap; align-items: center; gap: 8px; }
  button, input, select, textarea {
    font: inherit; color: var(--text); background: var(--surface-2);
    border: 1px solid var(--border); border-radius: 9px; padding: 7px 12px;
  }
  button { cursor: pointer; transition: .15s ease; }
  button:hover { border-color: var(--accent); background: #1e2a4d; }
  button.primary { background: linear-gradient(135deg,#0284c7,#0ea5e9); border-color: transparent; font-weight: 600; }
  button.danger { background: #881337; border-color: #fb7185; font-weight: 600; }
  button.active { background: #0c4a6e; border-color: var(--accent); color: #fff; }
  .tabs { display: flex; flex-wrap: wrap; gap: 8px; margin: 16px 0; }
  .kpis { display: grid; grid-template-columns: repeat(auto-fit, minmax(180px, 1fr)); gap: 12px; margin-bottom: 16px; }
  .card { background: var(--surface); border: 1px solid var(--border); border-radius: 14px; padding: 16px; margin-bottom: 14px; }
  .kpi-label { font-size: 12px; color: var(--muted); margin-bottom: 6px; text-transform: uppercase; letter-spacing: .5px; }
  .kpi-val { font-size: 26px; font-weight: 700; }
  .kpi-sub { font-size: 12px; color: var(--muted); margin-top: 4px; }
  h2 { margin: 0 0 10px; font-size: 15px; color: var(--accent); }
  .narrative { line-height: 1.65; color: #dbeafe; font-size: 15px; margin: 0; }
  .bar-row { display: grid; grid-template-columns: 120px 1fr 84px; align-items: center; gap: 10px; margin: 9px 0; font-size: 13px; }
  .bar-track { height: 10px; background: #0f172a; border-radius: 99px; overflow: hidden; }
  .bar-fill { height: 100%; border-radius: 99px; transition: width .3s ease; }
  .hourly { display: grid; grid-template-columns: repeat(24, 1fr); gap: 4px; align-items: end; height: 108px; margin-top: 12px; }
  .h-col { display: flex; flex-direction: column; align-items: center; height: 100%; justify-content: flex-end; gap: 4px; }
  .h-bar { width: 100%; border-radius: 4px 4px 2px 2px; min-height: 3px; background: var(--accent); }
  .h-bar.night { background: var(--pink); }
  .h-bar.empty { background: #1e293b; }
  .h-lbl { font-size: 10px; color: var(--muted); }
  .timeline-item {
    display: grid; grid-template-columns: 98px 110px 140px 64px 1fr auto;
    gap: 10px; align-items: center; padding: 10px 12px; border-bottom: 1px solid rgba(38,49,85,.6); font-size: 13px;
  }
  .timeline-item:last-child { border-bottom: 0; }
  .rule-item { display: flex; align-items: center; justify-content: space-between; padding: 8px 10px; border-bottom: 1px solid rgba(38,49,85,.6); font-size: 13px; }
  .badge { font-size: 11px; padding: 2px 8px; border-radius: 99px; text-align: center; font-weight: 600; background: #1e293b; }
  .muted { color: var(--muted); }
  .grid-2 { display: grid; grid-template-columns: repeat(auto-fit, minmax(300px, 1fr)); gap: 14px; }
  .form-row { display: grid; gap: 6px; margin-bottom: 12px; }
  .form-row label { font-size: 12px; color: var(--muted); }
  .form-inline { display: flex; flex-wrap: wrap; gap: 8px; align-items: center; }
  .tracker-banner {
    display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 10px;
    background: linear-gradient(90deg, rgba(16,185,129,.14), rgba(56,189,248,.12));
    border: 1px solid rgba(52,211,153,.4); border-radius: 14px; padding: 12px 16px; margin-top: 14px;
  }
  .toast {
    position: fixed; bottom: 18px; right: 18px; background: #064e3b; color: #d1fae5;
    border: 1px solid #10b981; padding: 10px 14px; border-radius: 10px; font-size: 13px;
    box-shadow: 0 10px 30px rgba(0,0,0,.4); opacity: 0; transform: translateY(10px);
    transition: .2s ease; pointer-events: none;
  }
  .toast.show { opacity: 1; transform: translateY(0); }
  .hidden { display: none; }
  .del-btn { background: transparent; border-color: transparent; color: var(--muted); padding: 4px 8px; }
  .del-btn:hover { color: var(--red); border-color: var(--red); }
  .live-dot { display: inline-block; width: 8px; height: 8px; border-radius: 50%; background: var(--green); margin-right: 6px; }
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div class="brand">
      <div class="logo">D</div>
      <div>
        <h1>Dayline</h1>
        <small>Daily Phone Activity Journal · C++17 Engine</small>
      </div>
    </div>
    <div class="controls">
      <button onclick="shiftDay(-1)">← Prev</button>
      <input type="date" id="datePicker" onchange="loadState(this.value)" />
      <button onclick="shiftDay(1)">Next →</button>
      <button onclick="goToday()">Today</button>
      <button id="liveBtn" onclick="toggleLive()">Inbox Watch: OFF</button>
      <button class="primary" onclick="openPhoneModal()">📱 Get on Phone</button>
    </div>
  </header>

  <div class="tracker-banner" id="trackerBanner">
    <div>
      <strong style="color:var(--accent);">Live Session Tracker</strong>
      <div class="muted" id="trackerStatus" style="font-size:12px;">Idle — enter an app and click Start Tracking when ready.</div>
    </div>
    <div class="form-inline" id="trackerIdleControls">
      <input id="trkApp" placeholder="App name (e.g. Notion)" style="width:170px;" />
      <input id="trkNote" placeholder="Note (optional)" style="width:170px;" />
      <button class="primary" onclick="startTracker()">▶ Start Tracking</button>
    </div>
    <div class="form-inline hidden" id="trackerActiveControls">
      <span id="trkTimer" style="font-variant-numeric:tabular-nums;font-weight:700;font-size:18px;color:var(--green);">00:00</span>
      <button class="danger" onclick="stopTracker()">■ Stop & Save</button>
    </div>
  </div>

  <div class="tabs">
    <button class="tab active" data-tab="overview" onclick="switchTab('overview')">1. Overview</button>
    <button class="tab" data-tab="log" onclick="switchTab('log')">2. Log Activity</button>
    <button class="tab" data-tab="timeline" onclick="switchTab('timeline')">3. Timeline & Search</button>
    <button class="tab" data-tab="insights" onclick="switchTab('insights')">4. Insights</button>
    <button class="tab" data-tab="journal" onclick="switchTab('journal')">5. Journal & Goals</button>
    <button class="tab" data-tab="rules" onclick="switchTab('rules')">6. Rules & CSV Import</button>
  </div>

  <section id="tab-overview">
    <div class="kpis" id="kpis"></div>
    <div class="card">
      <h2>Auto-Generated Daily Journal</h2>
      <p class="narrative" id="narrative"></p>
    </div>
    <div class="grid-2">
      <div class="card">
        <h2>Category Breakdown</h2>
        <div id="catBars"></div>
      </div>
      <div class="card">
        <h2>24-Hour Activity Rhythm</h2>
        <div class="muted" id="peakLabel" style="font-size:12px;"></div>
        <div class="hourly" id="hourlyChart"></div>
      </div>
    </div>
  </section>

  <section id="tab-log" class="hidden">
    <div class="card">
      <h2>Manual Phone Activity Logger</h2>
      <div class="grid-2">
        <div class="form-row"><label>Start Time (HH:MM)</label><input id="addTime" type="time" /></div>
        <div class="form-row"><label>Duration (minutes)</label><input id="addDur" type="number" min="1" max="1440" value="15" /></div>
      </div>
      <div class="grid-2">
        <div class="form-row"><label>App Name</label><input id="addApp" placeholder="WhatsApp, Notion, YouTube..." /></div>
        <div class="form-row"><label>Category</label>
          <select id="addCat">
            <option value="">Auto-detect (uses custom rules)</option>
            <option>Productivity</option><option>Communication</option><option>Social</option>
            <option>Media</option><option>Health</option><option>Finance</option>
            <option>Utilities</option><option>Other</option>
          </select>
        </div>
      </div>
      <div class="form-row"><label>Context Note (optional)</label><input id="addNote" placeholder="Why did you open this app?" /></div>
      <div class="form-inline" style="margin-bottom:12px;">
        <label style="display:flex;align-items:center;gap:6px;font-size:13px;color:var(--muted);">
          <input type="checkbox" id="addPickup" checked /> Count as a phone pickup
        </label>
      </div>
      <button class="primary" onclick="addEvent()">Log Session</button>
    </div>
  </section>

  <section id="tab-timeline" class="hidden">
    <div class="card">
      <div class="form-inline" style="justify-content:space-between;margin-bottom:12px;">
        <h2 style="margin:0;">Activity Timeline</h2>
        <div class="form-inline">
          <select id="catFilter" onchange="renderTimeline()">
            <option value="">All Categories</option>
            <option>Productivity</option><option>Communication</option><option>Social</option>
            <option>Media</option><option>Health</option><option>Finance</option>
            <option>Utilities</option><option>Other</option>
          </select>
          <input id="searchBox" placeholder="Search app or note..." oninput="renderTimeline()" />
        </div>
      </div>
      <div id="timelineList"></div>
    </div>
  </section>

  <section id="tab-insights" class="hidden">
    <div class="grid-2">
      <div class="card">
        <h2>Top Apps</h2>
        <div id="topApps"></div>
      </div>
      <div class="card">
        <h2>7-Day Screen Time Trend</h2>
        <div id="trendBars"></div>
      </div>
    </div>
  </section>

  <section id="tab-journal" class="hidden">
    <div class="card">
      <h2>Personal Reflection & Daily Goal</h2>
      <div class="grid-2">
        <div class="form-row">
          <label>Mood</label>
          <select id="noteMood">
            <option>Great</option><option>Good</option><option>Neutral</option>
            <option>Tired</option><option>Stressed</option>
          </select>
        </div>
        <div class="form-row">
          <label>Daily Screen Time Goal (minutes)</label>
          <input type="number" id="noteGoal" min="30" max="720" />
        </div>
      </div>
      <div class="form-row">
        <label>Daily Highlight</label>
        <input type="text" id="noteHighlight" placeholder="Best moment or win of the day..." />
      </div>
      <div class="form-row">
        <label>Reflection</label>
        <textarea id="noteReflection" rows="4" placeholder="What did you notice about your phone habits today?"></textarea>
      </div>
      <div class="form-inline">
        <button class="primary" onclick="saveNote()">Save Journal</button>
        <button onclick="exportReport()">Export Markdown Report</button>
      </div>
    </div>
  </section>

  <section id="tab-rules" class="hidden">
    <div class="grid-2">
      <div class="card">
        <h2>Custom Auto-Categorization Rules</h2>
        <p class="muted" style="font-size:12px;margin-top:0;">Map any app name pattern to a category. Saving a rule automatically re-categorizes matching existing sessions.</p>
        <div class="form-inline" style="margin-bottom:12px;">
          <input id="rulePattern" placeholder="App pattern (e.g. figma)" style="flex:1;min-width:140px;" />
          <select id="ruleCategory">
            <option>Productivity</option><option>Communication</option><option>Social</option>
            <option>Media</option><option>Health</option><option>Finance</option>
            <option>Utilities</option><option>Other</option>
          </select>
          <button class="primary" onclick="addRule()">Save Rule</button>
        </div>
        <div id="rulesList"></div>
      </div>
      <div class="card">
        <h2>Bulk CSV Import & Inbox Sync</h2>
        <p class="muted" style="font-size:12px;margin-top:0;">
          Format: <code>date,start_time,duration_min,app_name,category,pickup,note</code><br>
          Or append rows to <code id="inboxPath" style="color:#fff;">data/phone_inbox.csv</code> and sync.
        </p>
        <div class="form-row">
          <textarea id="csvPaste" rows="4" placeholder="2026-12-24,09:30,20,Notion,Productivity,1,Morning planning"></textarea>
        </div>
        <div class="form-inline">
          <button class="primary" onclick="importCsv()">Import Pasted CSV</button>
          <button onclick="syncInbox()">Sync Inbox File</button>
        </div>
        <p class="muted" id="totalStoreInfo" style="font-size:12px;margin-top:12px;"></p>
      </div>
    </div>
  </section>
</div>

<div class="toast" id="toast"></div>

<div id="phoneModal" class="hidden" style="position:fixed;inset:0;background:rgba(5,8,18,.78);display:none;place-items:center;padding:16px;z-index:50;">
  <div class="card" style="max-width:440px;width:100%;margin:0;">
    <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:10px;">
      <h2 style="margin:0;">📱 Open &amp; Download on Phone</h2>
      <button class="del-btn" onclick="closePhoneModal()">✕</button>
    </div>
    <p class="muted" style="font-size:13px;line-height:1.6;margin-top:0;">
      Dayline is installable as a <strong>Progressive Web App (PWA)</strong> — no app store required.
    </p>
    <div class="form-inline" style="margin-bottom:12px;">
      <button id="installPwaBtn" class="primary hidden" onclick="installPwa()">Install Dayline App</button>
      <a href="/download/events.csv" style="text-decoration:none;"><button type="button">⬇ Download CSV Data</button></a>
      <a id="dlReportLink" href="/download/report.md" style="text-decoration:none;"><button type="button">⬇ Download Report (.md)</button></a>
    </div>
    <div style="background:var(--surface-2);border:1px solid var(--border);border-radius:10px;padding:12px;font-size:12px;line-height:1.65;">
      <strong>Android (Chrome):</strong> Tap <code>⋮</code> → <em>Install app</em> or <em>Add to Home screen</em>.<br>
      <strong>iPhone (Safari):</strong> Tap <em>Share</em> → <em>Add to Home Screen</em>.
    </div>
  </div>
</div>

<script>
const catColors = {
  Productivity: '#34d399', Communication: '#38bdf8', Social: '#e879f9',
  Media: '#fbbf24', Health: '#4ade80', Finance: '#60a5fa',
  Utilities: '#cbd5e1', Other: '#94a3b8'
};
let state = null;
let liveTimer = null;
let tickerTimer = null;
let trackerElapsedLocal = 0;

function fmtDur(m) {
  if (!m || m <= 0) return '0m';
  const h = Math.floor(m / 60), r = m % 60;
  return h === 0 ? `${r}m` : r === 0 ? `${h}h` : `${h}h ${r}m`;
}
function fmtClock(sec) {
  const m = Math.floor(sec / 60), s = sec % 60;
  return `${String(m).padStart(2,'0')}:${String(s).padStart(2,'0')}`;
}
function toast(msg) {
  const el = document.getElementById('toast');
  el.textContent = msg; el.classList.add('show');
  setTimeout(() => el.classList.remove('show'), 2800);
}
function esc(s) {
  return String(s || '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}
function switchTab(name) {
  document.querySelectorAll('.tab').forEach(b => b.classList.toggle('active', b.dataset.tab === name));
  ['overview','log','timeline','insights','journal','rules'].forEach(t => {
    document.getElementById('tab-' + t).classList.toggle('hidden', t !== name);
  });
}
function setDefaultTime() {
  const now = new Date();
  document.getElementById('addTime').value =
    `${String(now.getHours()).padStart(2,'0')}:${String(now.getMinutes()).padStart(2,'0')}`;
}
async function loadState(date) {
  const q = date ? `?date=${encodeURIComponent(date)}` : '';
  const res = await fetch('/api/state' + q);
  state = await res.json();
  renderAll();
}
function shiftDay(delta) {
  const d = new Date((state?.date || new Date().toISOString().slice(0,10)) + 'T12:00:00');
  d.setDate(d.getDate() + delta);
  loadState(d.toISOString().slice(0,10));
}
function goToday() { loadState(state?.today || ''); }
function toggleLive() {
  const btn = document.getElementById('liveBtn');
  if (liveTimer) {
    clearInterval(liveTimer); liveTimer = null;
    btn.innerHTML = 'Inbox Watch: OFF'; btn.classList.remove('active');
    toast('Inbox watch stopped.');
  } else {
    liveTimer = setInterval(async () => {
      const r = await fetch(`/api/sync?date=${encodeURIComponent(state.date)}`, {method:'POST'});
      const data = await r.json();
      if (data.added > 0) { state = data.state; renderAll(); toast(data.message); }
    }, 3000);
    btn.innerHTML = '<span class="live-dot"></span>Inbox Watch: ON'; btn.classList.add('active');
    toast('Watching data/phone_inbox.csv every 3s.');
  }
}
function syncTrackerUI() {
  const t = state.tracker;
  const idleCtrl = document.getElementById('trackerIdleControls');
  const actCtrl = document.getElementById('trackerActiveControls');
  const status = document.getElementById('trackerStatus');
  if (tickerTimer) { clearInterval(tickerTimer); tickerTimer = null; }
  if (t.active) {
    idleCtrl.classList.add('hidden');
    actCtrl.classList.remove('hidden');
    trackerElapsedLocal = t.elapsedSeconds;
    status.innerHTML = `<span class="live-dot"></span>Tracking <strong>${esc(t.appName)}</strong> since ${t.startTime}`;
    document.getElementById('trkTimer').textContent = fmtClock(trackerElapsedLocal);
    tickerTimer = setInterval(() => {
      trackerElapsedLocal += 1;
      document.getElementById('trkTimer').textContent = fmtClock(trackerElapsedLocal);
    }, 1000);
  } else {
    idleCtrl.classList.remove('hidden');
    actCtrl.classList.add('hidden');
    status.textContent = 'Idle — enter an app and click Start Tracking when ready.';
  }
}
function renderAll() {
  const s = state.summary, n = state.note;
  document.getElementById('datePicker').value = state.date;
  document.getElementById('inboxPath').textContent = state.inboxPath;
  document.getElementById('totalStoreInfo').textContent = `Total real events stored: ${state.totalEventsCount}`;
  syncTrackerUI();

  const scoreCol = s.focusScore >= 75 ? 'var(--green)' : s.focusScore >= 50 ? 'var(--amber)' : 'var(--red)';
  const underGoal = s.totalMinutes <= n.screenTimeGoalMin;
  document.getElementById('kpis').innerHTML = `
    <div class="card" style="margin:0;"><div class="kpi-label">Screen Time</div>
      <div class="kpi-val" style="color:${underGoal?'var(--green)':'var(--amber)'}">${fmtDur(s.totalMinutes)}</div>
      <div class="kpi-sub">Goal: ${fmtDur(n.screenTimeGoalMin)} ${underGoal?'(Met)':'(Over)'}</div></div>
    <div class="card" style="margin:0;"><div class="kpi-label">Focus Score</div>
      <div class="kpi-val" style="color:${scoreCol}">${s.focusScore}<span style="font-size:15px;color:var(--muted)">/100</span></div>
      <div class="kpi-sub">${esc(s.focusLabel)}</div></div>
    <div class="card" style="margin:0;"><div class="kpi-label">Pickups</div>
      <div class="kpi-val" style="color:var(--accent)">${s.totalPickups}</div>
      <div class="kpi-sub">${s.totalSessions} sessions logged</div></div>
    <div class="card" style="margin:0;"><div class="kpi-label">Longest Focus Gap</div>
      <div class="kpi-val" style="color:var(--green)">${fmtDur(s.longestFocusMin)}</div>
      <div class="kpi-sub">Top app: ${esc(s.topApp || '—')} (${fmtDur(s.topAppMinutes)})</div></div>`;

  document.getElementById('narrative').textContent = s.totalSessions === 0
    ? `No activity logged for ${state.date} yet. Start a live session above, log an activity in tab 2, or import CSV rows in tab 6.`
    : s.autoNarrative;

  const maxCat = Math.max(1, ...(s.categories.map(c => c.minutes)));
  document.getElementById('catBars').innerHTML = s.categories.length
    ? s.categories.map(c => {
        const pct = s.totalMinutes > 0 ? Math.round(100 * c.minutes / s.totalMinutes) : 0;
        const col = catColors[c.name] || '#94a3b8';
        return `<div class="bar-row"><span>${esc(c.name)}</span>
          <div class="bar-track"><div class="bar-fill" style="width:${(c.minutes/maxCat*100).toFixed(1)}%;background:${col}"></div></div>
          <span style="text-align:right;color:var(--muted)">${fmtDur(c.minutes)} (${pct}%)</span></div>`;
      }).join('')
    : '<p class="muted">No activity recorded yet.</p>';

  const maxHr = Math.max(1, ...s.hourlyMinutes);
  document.getElementById('peakLabel').textContent = s.totalSessions === 0
    ? 'Peak hour will appear once activity is logged.'
    : `Peak hour: ${String(s.peakHour).padStart(2,'0')}:00 (${fmtDur(s.peakHourMinutes)}) · Late-night: ${fmtDur(s.lateNightMinutes)}`;
  document.getElementById('hourlyChart').innerHTML = s.hourlyMinutes.map((v, h) => {
    const pct = v === 0 ? 4 : Math.max(10, Math.round(v / maxHr * 100));
    const cls = v === 0 ? 'empty' : (h >= 22 || h < 5 ? 'night' : '');
    const lbl = h % 3 === 0 ? String(h).padStart(2,'0') : '';
    return `<div class="h-col" title="${String(h).padStart(2,'0')}:00 — ${fmtDur(v)}">
      <div class="h-bar ${cls}" style="height:${pct}%"></div><span class="h-lbl">${lbl}</span></div>`;
  }).join('');

  renderTimeline();

  const maxApp = Math.max(1, ...(s.apps.map(a => a.minutes)));
  document.getElementById('topApps').innerHTML = s.apps.length
    ? s.apps.slice(0, 8).map(a => {
        const col = catColors[a.category] || '#94a3b8';
        return `<div class="bar-row"><span>${esc(a.name)}</span>
          <div class="bar-track"><div class="bar-fill" style="width:${(a.minutes/maxApp*100).toFixed(1)}%;background:${col}"></div></div>
          <span style="text-align:right;color:var(--muted)">${fmtDur(a.minutes)}</span></div>`;
      }).join('')
    : '<p class="muted">No app usage recorded yet.</p>';

  const maxTr = Math.max(1, ...(state.trend.map(t => t.minutes)));
  document.getElementById('trendBars').innerHTML = state.trend.map(t => {
    const isCur = t.date === state.date;
    return `<div class="bar-row"><span style="color:${isCur?'var(--accent)':'var(--muted)'}">${t.date.slice(5)}</span>
      <div class="bar-track"><div class="bar-fill" style="width:${(t.minutes/maxTr*100).toFixed(1)}%;background:${isCur?'var(--green)':'var(--accent)'}"></div></div>
      <span style="text-align:right;color:var(--muted)">${fmtDur(t.minutes)}</span></div>`;
  }).join('');

  document.getElementById('noteMood').value = n.mood || 'Good';
  document.getElementById('noteGoal').value = n.screenTimeGoalMin || 180;
  document.getElementById('noteHighlight').value = n.highlight || '';
  document.getElementById('noteReflection').value = n.reflection || '';

  document.getElementById('rulesList').innerHTML = state.rules.length
    ? state.rules.map(r => `<div class="rule-item">
        <span><strong>${esc(r.pattern)}</strong> → <span style="color:${catColors[r.category]||'#cbd5e1'}">${esc(r.category)}</span></span>
        <button class="del-btn" onclick="deleteRule('${esc(r.pattern)}')">✕</button>
      </div>`).join('')
    : '<p class="muted" style="font-size:12px;">No custom rules added yet.</p>';
}
function renderTimeline() {
  const cat = document.getElementById('catFilter').value;
  const q = document.getElementById('searchBox').value.trim().toLowerCase();
  const rows = state.events.filter(ev => {
    if (cat && ev.category !== cat) return false;
    if (q && !(ev.appName + ' ' + ev.note + ' ' + ev.category).toLowerCase().includes(q)) return false;
    return true;
  });
  document.getElementById('timelineList').innerHTML = rows.length
    ? rows.map(ev => {
        const col = catColors[ev.category] || '#94a3b8';
        return `<div class="timeline-item">
          <span style="font-variant-numeric:tabular-nums;">${ev.startTime}–${ev.endTime}</span>
          <span class="badge" style="color:${col};border:1px solid ${col}44;">${esc(ev.category)}</span>
          <strong>${esc(ev.appName)}</strong>
          <span style="text-align:right;color:var(--muted);">${fmtDur(ev.durationMin)}</span>
          <span class="muted">${esc(ev.note)}</span>
          <button class="del-btn" title="Delete" onclick="deleteEvent('${esc(ev.id)}')">✕</button>
        </div>`;
      }).join('')
    : '<p class="muted">No matching sessions for this date.</p>';
}
async function startTracker() {
  const appName = document.getElementById('trkApp').value.trim();
  const note = document.getElementById('trkNote').value.trim();
  const r = await fetch('/api/tracker/start', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({appName, note})});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); document.getElementById('trkApp').value = ''; document.getElementById('trkNote').value = ''; }
  else { toast(d.error || 'Enter an app name.'); }
}
async function stopTracker() {
  const r = await fetch('/api/tracker/stop', {method:'POST'});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); }
  else { toast(d.error || 'No active session.'); }
}
async function addEvent() {
  const payload = {
    date: state.date,
    startTime: document.getElementById('addTime').value,
    durationMin: parseInt(document.getElementById('addDur').value || '15', 10),
    appName: document.getElementById('addApp').value,
    category: document.getElementById('addCat').value,
    note: document.getElementById('addNote').value,
    isPickup: document.getElementById('addPickup').checked
  };
  const r = await fetch('/api/events', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify(payload)});
  const d = await r.json();
  if (d.ok) {
    state = d.state; renderAll(); toast(d.message);
    document.getElementById('addApp').value = '';
    document.getElementById('addNote').value = '';
  } else { toast(d.error || 'Could not add session.'); }
}
async function deleteEvent(id) {
  const r = await fetch('/api/events', {method:'DELETE', headers:{'Content-Type':'application/json'}, body: JSON.stringify({id})});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); }
}
async function saveNote() {
  const payload = {
    date: state.date,
    mood: document.getElementById('noteMood').value,
    screenTimeGoalMin: parseInt(document.getElementById('noteGoal').value || '180', 10),
    highlight: document.getElementById('noteHighlight').value,
    reflection: document.getElementById('noteReflection').value
  };
  const r = await fetch('/api/note', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify(payload)});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); }
}
async function exportReport() {
  const r = await fetch('/api/export', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({date: state.date})});
  const d = await r.json();
  toast(d.message || 'Done.');
}
async function addRule() {
  const pattern = document.getElementById('rulePattern').value.trim();
  const category = document.getElementById('ruleCategory').value;
  const r = await fetch('/api/rules', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({pattern, category})});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); document.getElementById('rulePattern').value = ''; }
  else { toast(d.error || 'Could not save rule.'); }
}
async function deleteRule(pattern) {
  const r = await fetch('/api/rules', {method:'DELETE', headers:{'Content-Type':'application/json'}, body: JSON.stringify({pattern})});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); }
}
async function importCsv() {
  const csv = document.getElementById('csvPaste').value;
  const r = await fetch(`/api/import?date=${encodeURIComponent(state.date)}`, {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({csv})});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); document.getElementById('csvPaste').value = ''; }
}
async function syncInbox() {
  const r = await fetch(`/api/sync?date=${encodeURIComponent(state.date)}`, {method:'POST'});
  const d = await r.json();
  if (d.ok) { state = d.state; renderAll(); toast(d.message); }
}
let deferredPrompt = null;
window.addEventListener('beforeinstallprompt', (e) => {
  e.preventDefault();
  deferredPrompt = e;
  document.getElementById('installPwaBtn').classList.remove('hidden');
});
function openPhoneModal() {
  const modal = document.getElementById('phoneModal');
  modal.classList.remove('hidden');
  modal.style.display = 'grid';
  document.getElementById('dlReportLink').href = `/download/report.md?date=${encodeURIComponent(state?.date || '')}`;
}
function closePhoneModal() {
  const modal = document.getElementById('phoneModal');
  modal.classList.add('hidden');
  modal.style.display = 'none';
}
async function installPwa() {
  if (!deferredPrompt) return;
  deferredPrompt.prompt();
  await deferredPrompt.userChoice;
  deferredPrompt = null;
  document.getElementById('installPwaBtn').classList.add('hidden');
}
setDefaultTime();
loadState('');
</script>
</body>
</html>
)DAYLINE_HTML";
}

} // namespace dayline
