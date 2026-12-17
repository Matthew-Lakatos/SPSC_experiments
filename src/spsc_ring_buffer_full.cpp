#include <iostream>
#include <utility>
#include <atomic>
#include <cassert>

template <typename T, size_t size>
class SpscRingBuffer_full {

    public:

        SpscRingBuffer_full() {
            static_assert ((size & (size - 1)) == 0);
            static_assert (size > 0);

            this->head_ = 0;
            this->tail_ = 0;
        }

        ~SpscRingBuffer_full() = default;

        bool try_push(T data) {
            size_t tail = tail_.load(std::memory_order_relaxed);

            if (tail - cached_head == size) {
                cached_head = head_.load(std::memory_order_acquire);
                if (tail - cached_head == size) {
                    return false;
                }
            }

            memory[tail & (size - 1)] = data;
            tail_.store(tail + 1, std::memory_order_release);
            return true;
        }

        bool try_pop(T& out) {
            size_t head = head_.load(std::memory_order_relaxed);

            if (head == cached_tail) {
                cached_tail = tail_.load(std::memory_order_acquire);
                if (head == cached_tail) {
                    return false;
                }
            }

            out = memory[head & (size - 1)];
            head_.store(head + 1, std::memory_order_release);
            return true;
        }

        bool is_empty() const {
            return (head_ == tail_);
        }

        bool is_full() const {
            return (tail_ - head_ == size);
        }

    private:

        alignas(64) std::atomic<size_t> tail_;
        size_t cached_head = 0; // no aligning because no false sharing risk, maximise cache hits

        alignas(64) std::atomic<size_t> head_; // seperating, the process space of each function hot path
        size_t cached_tail = 0;

        alignas(64) T memory[size];

};
