#pragma once
#include "blocking_queue.hpp"
#include "event.hpp"
#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>
namespace ncu{
    // Copies every event to all subscribers. Each one has its own bounded queue,
    // so a slow subscriber delays neither the others nor the publisher.
    // Thread-safe. Must outlive its subscriptions.
    class Broadcaster{
        private:
            using Queue = BlockingQueue<Event>;

        public:
            static constexpr std::size_t kMaxSubscribers = 32;
            static constexpr std::size_t kQueueCapacity = 256;

            // Unsubscribes in the destructor.
            class Subscription{
                public:
                    // Use Broadcaster::subscribe() instead: it also registers the queue.
                    Subscription(Broadcaster& broadcaster, std::shared_ptr<Queue> queue)
                    : broadcaster_(broadcaster), queue_(std::move(queue)){}
                    ~Subscription(){
                        broadcaster_.unsubscribe(queue_);
                    }
                    Subscription(const Subscription&)=delete;
                    Subscription& operator=(const Subscription&)=delete;

                    // PopError::Closed means that the server is stopping or that the subscriber was too slow.
                    std::expected<Event, PopError> popUntil(std::chrono::steady_clock::time_point deadline){
                        return queue_->popUntil(deadline);
                    }

                private:
                    Broadcaster& broadcaster_;
                    std::shared_ptr<Queue> queue_;
            };

            explicit Broadcaster(std::size_t maxSubscribers = kMaxSubscribers, std::size_t queueCapacity = kQueueCapacity)
            : maxSubscribers_(maxSubscribers), queueCapacity_(queueCapacity){}

            // Returns nullptr if there are too many subscribers or the broadcaster is closed.
            std::unique_ptr<Subscription> subscribe();

            // A subscriber whose queue is full is disconnected instead of losing single events:
            // a lost "alarm cleared" would leave a wrong alarm on its screen forever,
            // while after reconnecting it reads the current state again.
            void publish(const Event& event);

            // Wakes up all subscribers and refuses new ones.
            void close();

            std::size_t getSubscriberCount() const;

        private:
            void unsubscribe(const std::shared_ptr<Queue>& queue);

            const std::size_t maxSubscribers_;
            const std::size_t queueCapacity_;
            mutable std::mutex mutex_;
            std::vector<std::shared_ptr<Queue>> queues_;
            bool closed_ = false;
    };
}
