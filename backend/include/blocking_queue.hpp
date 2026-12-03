#pragma once
#include <condition_variable>
#include <mutex>
#include <optional>
#include <queue>
#include <utility>
namespace ncu{
    template<typename T>
    class BlockingQueue{
        public:
            // Returns false and drops the item if the queue is closed.
            bool push(T item){
                {
                    const std::scoped_lock lock(mutex_);
                    if(closed_) return false;
                    items_.push(std::move(item));
                }
                notEmpty_.notify_one();
                return true;
            }

            // Waits for an item. Items pushed before close() are still delivered;
            // after the last one the result is nullopt.
            std::optional<T> pop(){
                std::unique_lock lock(mutex_);
                notEmpty_.wait(lock, [this]{ return closed_ || !items_.empty(); });
                if(items_.empty()) return std::nullopt;
                std::optional<T> item(std::move(items_.front()));
                items_.pop();
                return item;
            }

            void close(){
                {
                    const std::scoped_lock lock(mutex_);
                    closed_ = true;
                }
                notEmpty_.notify_all();
            }

        private:
            std::mutex mutex_;
            std::condition_variable notEmpty_;
            std::queue<T> items_;
            bool closed_ = false;
    };
}
