#pragma once

#include "models.hpp"
#include "storage.hpp"
#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace dayline {

class WebServer {
public:
    WebServer(Storage& storage,
              std::vector<ActivityEvent>& events,
              std::map<std::string, JournalNote>& notes,
              int port = 8080);

    // Starts blocking HTTP server loop; returns false if socket bind/listen fails
    bool serve();

private:
    Storage& storage_;
    std::vector<ActivityEvent>& events_;
    std::map<std::string, JournalNote>& notes_;
    int port_;

    // Live Start/Stop Session Tracker (only active when user clicks Start)
    bool trackerActive_ = false;
    std::time_t trackerStartEpoch_ = 0;
    std::string trackerStartDate_;
    std::string trackerStartTime_;
    std::string trackerAppName_;
    std::string trackerNote_;

    struct HttpRequest {
        std::string method;
        std::string path;
        std::string query;
        std::string body;
    };

    static std::string jsonEscape(const std::string& s);
    static std::string urlDecode(const std::string& s);
    static std::map<std::string, std::string> parseQuery(const std::string& query);
    static std::string extractJsonString(const std::string& json, const std::string& key);
    static int extractJsonInt(const std::string& json, const std::string& key, int defaultVal);
    static bool extractJsonBool(const std::string& json, const std::string& key, bool defaultVal);

    std::string handleRequest(const HttpRequest& req);
    std::string buildStateJson(const std::string& date);
    JournalNote& ensureNote(const std::string& date);
    void sortAndSaveEvents();
    static std::string httpResponse(int statusCode,
                                    const std::string& statusText,
                                    const std::string& contentType,
                                    const std::string& body);
    static const char* indexHtml();
};

} // namespace dayline
