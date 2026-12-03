#include "http_server.hpp"
#include "serialization.hpp"
#include <chrono>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>

namespace ncu{
    namespace {
        constexpr std::size_t kMaxBodyBytes = 64 * 1024;
        // Also limits how long an unfinished request can delay the shutdown.
        constexpr std::chrono::milliseconds kReadTimeout{1000};
        // A client that does not read its stream for this long is disconnected.
        constexpr std::chrono::milliseconds kWriteTimeout{1000};
        constexpr std::chrono::seconds kPingInterval{15};
        // Every event stream occupies a thread. The rest are left for ordinary requests.
        constexpr std::size_t kMinThreads = 8;
        constexpr std::size_t kMaxThreads = Broadcaster::kMaxSubscribers + 32;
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

    HttpServer::HttpServer(Api& api, Broadcaster& broadcaster, const std::string& host, int port)
    : api_(api), broadcaster_(broadcaster){
        // The default option is SO_REUSEPORT: a second instance would silently share the port.
        server_.set_socket_options([](socket_t socket){
            httplib::set_socket_opt(socket, SOL_SOCKET, SO_REUSEADDR, 1);
        });
        server_.set_payload_max_length(kMaxBodyBytes);
        server_.set_read_timeout(kReadTimeout);
        server_.set_write_timeout(kWriteTimeout);
        server_.set_tcp_nodelay(true); // send small events at once
        server_.new_task_queue = []{ return new httplib::ThreadPool(kMinThreads, kMaxThreads); };
        addRoutes();
        if(!server_.bind_to_port(host, port)){
            throw std::runtime_error(std::format("cannot listen on {}:{}", host, port));
        }
        thread_ = std::jthread([this]{ server_.listen_after_bind(); });
        // Otherwise stop() could be called before the server starts listening.
        server_.wait_until_ready();
    }

    HttpServer::~HttpServer(){
        broadcaster_.close();
        server_.stop();
    }

    void HttpServer::streamEvents(httplib::Response& response){
        // httplib needs a copyable callback, so the subscription is shared.
        // It is destroyed together with the response when the client disconnects.
        const std::shared_ptr<Broadcaster::Subscription> subscription = broadcaster_.subscribe();
        if(!subscription){
            send(response, makeError(503, "unavailable", "too many event streams or the server is stopping"));
            return;
        }
        response.set_header("Cache-Control", "no-cache");
        response.set_chunked_content_provider("text/event-stream",
            [subscription, nextPing = std::chrono::steady_clock::now() + kPingInterval](std::size_t, httplib::DataSink& sink) mutable {
                const auto event = subscription->popUntil(nextPing);
                std::string text;
                if(event){
                    const std::optional<std::string> sse = toSse(*event);
                    if(!sse) return true;
                    text = *sse;
                }
                else if(event.error() == PopError::Closed){
                    sink.done();
                    return true;
                }
                else{
                    text = ": ping\n\n";
                    nextPing = std::chrono::steady_clock::now() + kPingInterval;
                }
                return sink.write(text.data(), text.size());
            });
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

        server_.Get("/api/v1/stats", [this](const Request&, Response& response){
            send(response, api_.getStats());
        });
        server_.Get("/api/v1/events", [this](const Request&, Response& response){
            streamEvents(response);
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
