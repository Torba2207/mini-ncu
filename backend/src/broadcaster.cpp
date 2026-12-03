#include "broadcaster.hpp"
#include <utility>

namespace ncu{
    std::unique_ptr<Broadcaster::Subscription> Broadcaster::subscribe(){
        const std::scoped_lock lock(mutex_);
        if(closed_ || queues_.size() >= maxSubscribers_) return nullptr;
        auto queue = std::make_shared<Queue>(queueCapacity_);
        queues_.push_back(queue);
        return std::make_unique<Subscription>(*this, std::move(queue));
    }

    void Broadcaster::publish(const Event& event){
        const std::scoped_lock lock(mutex_);
        for(const auto& queue : queues_){
            if(!queue->push(event)) queue->close();
        }
    }

    void Broadcaster::close(){
        const std::scoped_lock lock(mutex_);
        closed_ = true;
        for(const auto& queue : queues_) queue->close();
    }

    std::size_t Broadcaster::getSubscriberCount() const{
        const std::scoped_lock lock(mutex_);
        return queues_.size();
    }

    void Broadcaster::unsubscribe(const std::shared_ptr<Queue>& queue){
        const std::scoped_lock lock(mutex_);
        std::erase(queues_, queue);
    }
}
