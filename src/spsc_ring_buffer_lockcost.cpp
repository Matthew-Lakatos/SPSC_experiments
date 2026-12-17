#include <atomic>
#include <mutex>

template <typename T, size_t size>
class SpscRingBuffer_lockcost {
    public:
        SpscRingBuffer_lockcost() {
            static_assert(size > 0);
            static_assert((size & (size - 1)) == 0);

            this->head_ = 0;
            this->tail_ = 0;
        }

        ~SpscRingBuffer_lockcost() = default;

        bool try_push(T data) {
            std::lock_guard<std::mutex> lock(m);
            size_t tail = tail_.load(std::memory_order_acquire);
            if (tail - cached_head ==  size) {
                cached_head = head_.load(std::memory_order_acquire);
                if (tail - cached_head == size){
                    return false;
                }
            }

            memory[tail & (size - 1)] = data;
            tail_.store(tail + 1, std::memory_order_release);
            return true;
        }

        bool try_pop(T& out) {
            std::lock_guard<std::mutex> lock(m);
            size_t head = head_.load(std::memory_order_acquire);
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

    private:
        alignas(64) std::atomic<size_t> head_;
        size_t cached_tail = 0;

        alignas(64) std::atomic<size_t> tail_;
        size_t cached_head = 0;

        alignas(64) std::mutex m;

        alignas(64) T memory[size];
};