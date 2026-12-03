#pragma once
#include "api.hpp"
#include "broadcaster.hpp"
#include <httplib.h>
#include <string>
#include <thread>
namespace ncu{
    // Maps HTTP requests to Api calls. Stops and joins its threads in the destructor.
    // The API and the broadcaster must outlive the server.
    class HttpServer{
        public:
            // Throws std::runtime_error if the port cannot be opened.
            HttpServer(Api& api, Broadcaster& broadcaster, const std::string& host, int port);
            // Also closes the broadcaster: otherwise open event streams would never end.
            ~HttpServer();
            HttpServer(const HttpServer&)=delete;
            HttpServer& operator=(const HttpServer&)=delete;

        private:
            void addRoutes();
            void streamEvents(httplib::Response& response);

            Api& api_;
            Broadcaster& broadcaster_;
            httplib::Server server_;
            std::jthread thread_;
    };
}
