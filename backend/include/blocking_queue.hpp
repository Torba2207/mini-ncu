#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <expected>
#include <limits>
#include <mutex>
#include <optional>
#include <queue>
#include <utility>
namespace ncu{
    enum class PopError{
        Timeout, Closed
    };

    template<typename T>
    class BlockingQueue{
        public:
            explicit BlockingQueue(std::size_t capacity = std::numeric_limits<std::size_t>::max()) : capacity_(capacity){}

            // Never waits: returns false and drops the item if the queue is closed or full.
            bool push(T item){
                {
                    const std::scoped_lock lock(mutex_);
                    if(closed_ || items_.size() >= capacity_) return false;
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
                return takeFront();
            }

            // The same, but waits only until the deadline.
            std::expected<T, PopError> popUntil(std::chrono::steady_clock::time_point deadline){
                std::unique_lock lock(mutex_);
                const bool ready = notEmpty_.wait_until(lock, deadline, [this]{ return closed_ || !items_.empty(); });
                if(!ready) return std::unexpected(PopError::Timeout);
                if(items_.empty()) return std::unexpected(PopError::Closed);
                return takeFront();
            }

            void close(){
                {
                    const std::scoped_lock lock(mutex_);
                    closed_ = true;
                }
                notEmpty_.notify_all();
            }

        private:
            // mutex_ must be locked and the queue must not be empty.
            T takeFront(){
                T item(std::move(items_.front()));
                items_.pop();
                return item;
            }

            const std::size_t capacity_;
            std::mutex mutex_;
            std::condition_variable notEmpty_;
            std::queue<T> items_;
            bool closed_ = false;
    };
}
