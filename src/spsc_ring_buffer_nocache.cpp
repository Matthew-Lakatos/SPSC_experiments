#include <iostream>
#include <utility>
#include <atomic>
#include <cassert>

template <typename T, size_t size>
class SpscRingBuffer_nocache {

    public:

        SpscRingBuffer_nocache() {
            static_assert ((size & (size - 1)) == 0);
            static_assert (size > 0);

            this->head_ = 0;
            this->tail_ = 0;
        }

        ~SpscRingBuffer_nocache() = default;

        bool try_push(T data) {

            size_t tail = tail_.load(std::memory_order_relaxed);
            size_t head = head_.load(std::memory_order_acquire);

            if (!(tail - head == size)) {

                memory[tail & (size - 1)] = data;
                tail_.store(++tail, std::memory_order_release);
                return true;
                
            }

            return false;
        }

        bool try_pop(T& out) {

            size_t tail = tail_.load(std::memory_order_acquire);
            size_t head = head_.load(std::memory_order_relaxed);

            if (!(head == tail)) {
                out = memory[head & (size - 1)];
                head_.store(++head, std::memory_order_release);
                return true;
            }
            return false;
        }

        bool is_empty() const {
            return (head_ == tail_);
        }

        bool is_full() const {
            return (tail_ - head_ == size);
        }

    private:

        alignas(64) std::atomic<size_t> tail_;

        alignas(64) std::atomic<size_t> head_;

        alignas(64) T memory[size];

};