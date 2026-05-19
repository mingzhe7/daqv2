#ifndef THREAD_SAFE_QUEUE_H
#define THREAD_SAFE_QUEUE_H

#include <deque>  
#include <mutex>
#include <condition_variable>
#include <stdexcept> // 为了 std::runtime_error

template <typename T>
class ThreadSafeQueue {
private:
    std::deque<T> queue_; 
    mutable std::mutex mutex_;
    std::condition_variable cond_;
    bool stopped_ = false;

public:
    void push(T item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) return; // 如果已停止，则不再添加新项目
        queue_.push_back(std::move(item)); // 使用 push_back 保证行为和 std::queue 一致
        cond_.notify_one();
    }
    

    void push_front(T item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopped_) return;
        queue_.push_front(std::move(item));
        
        // 通常，消费者将项目放回头部的操作是给自己下次处理用的，
        // 所以我们在这里也唤醒一个等待者，以防消费者线程因为队列曾变空而睡眠。
        cond_.notify_one();
    }

    bool pop(T& item) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty() || stopped_) return false;
        item = std::move(queue_.front());
        queue_.pop_front(); // 使用 pop_front 保证行为和 std::queue 一致
        return true;
    }

    bool wait_and_pop(T& item) {
        std::unique_lock<std::mutex> lock(mutex_);
        cond_.wait(lock, [this] { 
            return !queue_.empty() || stopped_; 
        });
        if (stopped_ && queue_.empty()) return false;
        item = std::move(queue_.front());
        queue_.pop_front();
        return true;
    }
    
    // wait_and_pop 的超时版本
    bool wait_and_pop(T& item, std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!cond_.wait_for(lock, timeout, [this] { return !queue_.empty() || stopped_; })) {
            return false; // 超时
        }
        if (stopped_ && queue_.empty()) return false;
        item = std::move(queue_.front());
        queue_.pop_front();
        return true;
    }

    bool try_pop(T& item) {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock() || queue_.empty() || stopped_) {
            return false;
        }
        item = std::move(queue_.front());
        queue_.pop_front();
        return true;
    }
    
    T& front() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            throw std::runtime_error("Queue is empty");
        }
        return queue_.front();
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

    size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

    void stop() {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = true;
        cond_.notify_all();
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.clear();
        stopped_ = false;
        // 唤醒一切残留在 wait/wait_and_pop 上的线程，避免上一轮 stop() 阻塞的消费者
        // 在 start 重置后仍然挂死（重置只把 stopped_ 置 false，不会自动唤醒）。
        cond_.notify_all();
    }

    bool is_stopped() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return stopped_;
    }
};

#endif