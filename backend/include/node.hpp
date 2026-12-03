#pragma once
#include "shelf.hpp"
#include <mutex>
#include <utility>
namespace ncu{
    // Owns the shelf and its mutex. The shelf is reachable only while the mutex is locked.
    class Node{
        public:
            // Keep `action` short: no printing and no waiting inside.
            // The result is returned by value. Do not return pointers into the shelf:
            // they would be used without the lock.
            template<typename Action>
            auto withShelf(Action&& action){
                const std::scoped_lock lock(mutex_);
                return std::forward<Action>(action)(shelf_);
            }

            template<typename Action>
            auto withShelf(Action&& action) const{
                const std::scoped_lock lock(mutex_);
                return std::forward<Action>(action)(shelf_);
            }

        private:
            mutable std::mutex mutex_;
            Shelf shelf_;
    };
}
