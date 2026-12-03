#pragma once
#include "broadcaster.hpp"
#include "node.hpp"
#include "node_monitor.hpp"
#include <optional>
#include <string>
#include <string_view>
namespace ncu{
    struct ApiResponse{
        int status = 200;
        std::string body{};     // JSON, empty for 204
        std::string location{}; // value of the Location header, empty if there is none
    };

    ApiResponse makeError(int status, std::string_view error, std::string_view detail);

    // REST logic without any networking. All arguments come from the client and are not trusted.
    // Thread-safe. All constructor arguments must outlive the API.
    class Api{
        public:
            Api(Node& node, NodeMonitor& monitor, const Broadcaster& broadcaster)
            : node_(node), monitor_(monitor), broadcaster_(broadcaster){}

            ApiResponse getShelf() const;
            ApiResponse getCard(std::string_view slotText) const;
            ApiResponse getPort(std::string_view name) const;
            ApiResponse patchPort(std::string_view name, std::string_view body);
            ApiResponse getAlarms(const std::optional<std::string>& severity, const std::optional<std::string>& active) const;
            ApiResponse insertCard(std::string_view slotText, std::string_view body);
            ApiResponse removeCard(std::string_view slotText);
            ApiResponse getStats() const;

        private:
            Node& node_;
            NodeMonitor& monitor_;
            const Broadcaster& broadcaster_;
    };
}
