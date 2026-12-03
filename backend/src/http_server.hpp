#pragma once
#include "api.hpp"
#include <httplib.h>
#include <string>
#include <thread>
namespace ncu{
    // Maps HTTP requests to Api calls. Stops and joins its threads in the destructor.
    // The API must outlive the server.
    class HttpServer{
        public:
            // Throws std::runtime_error if the port cannot be opened.
            HttpServer(Api& api, const std::string& host, int port);
            ~HttpServer();
            HttpServer(const HttpServer&)=delete;
            HttpServer& operator=(const HttpServer&)=delete;

        private:
            void addRoutes();

            Api& api_;
            httplib::Server server_;
            std::jthread thread_;
    };
}
