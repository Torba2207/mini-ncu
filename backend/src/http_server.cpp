#include "http_server.hpp"
#include <chrono>
#include <exception>
#include <format>
#include <optional>
#include <stdexcept>

namespace ncu{
    namespace {
        constexpr std::size_t kMaxBodyBytes = 64 * 1024;
        // Also limits how long an unfinished request can delay the shutdown.
        constexpr std::chrono::milliseconds kReadTimeout{1000};
        constexpr const char* kJson = "application/json";

        void send(httplib::Response& response, const ApiResponse& result){
            response.status = result.status;
            if(!result.location.empty()) response.set_header("Location", result.location);
            if(!result.body.empty()) response.set_content(result.body, kJson);
        }

        std::optional<std::string> queryParam(const httplib::Request& request, const std::string& name){
            if(!request.has_param(name)) return std::nullopt;
            return request.get_param_value(name);
        }
    }

    HttpServer::HttpServer(Api& api, const std::string& host, int port) : api_(api){
        // The default option is SO_REUSEPORT: a second instance would silently share the port.
        server_.set_socket_options([](socket_t socket){
            httplib::set_socket_opt(socket, SOL_SOCKET, SO_REUSEADDR, 1);
        });
        server_.set_payload_max_length(kMaxBodyBytes);
        server_.set_read_timeout(kReadTimeout);
        addRoutes();
        if(!server_.bind_to_port(host, port)){
            throw std::runtime_error(std::format("cannot listen on {}:{}", host, port));
        }
        thread_ = std::jthread([this]{ server_.listen_after_bind(); });
        // Otherwise stop() could be called before the server starts listening.
        server_.wait_until_ready();
    }

    HttpServer::~HttpServer(){
        server_.stop();
    }

    void HttpServer::addRoutes(){
        using httplib::Request;
        using httplib::Response;

        server_.Get("/api/v1/shelf", [this](const Request&, Response& response){
            send(response, api_.getShelf());
        });
        server_.Get("/api/v1/cards/:slot", [this](const Request& request, Response& response){
            send(response, api_.getCard(request.path_params.at("slot")));
        });
        server_.Get("/api/v1/ports/:name", [this](const Request& request, Response& response){
            send(response, api_.getPort(request.path_params.at("name")));
        });
        server_.Patch("/api/v1/ports/:name", [this](const Request& request, Response& response){
            send(response, api_.patchPort(request.path_params.at("name"), request.body));
        });
        server_.Get("/api/v1/alarms", [this](const Request& request, Response& response){
            send(response, api_.getAlarms(queryParam(request, "severity"), queryParam(request, "active")));
        });
        server_.Post("/api/v1/slots/:slot/card", [this](const Request& request, Response& response){
            send(response, api_.insertCard(request.path_params.at("slot"), request.body));
        });
        server_.Delete("/api/v1/slots/:slot", [this](const Request& request, Response& response){
            send(response, api_.removeCard(request.path_params.at("slot")));
        });

        // Errors found by the library itself (unknown path, too large body) have no body yet.
        server_.set_error_handler([](const Request&, Response& response){
            if(!response.body.empty()) return;
            const std::string_view error = response.status == 404 ? "not_found" : "http_error";
            send(response, makeError(response.status, error, httplib::status_message(response.status)));
        });
        server_.set_exception_handler([](const Request&, Response& response, std::exception_ptr){
            send(response, makeError(500, "internal_error", "unexpected error"));
        });
    }
}
