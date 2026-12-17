#include <atomic>
#include <cstddef>

template <typename T, size_t size>
class SpscRingBuffer_seqcst {

    public:

        SpscRingBuffer_seqcst() {
            this->head_ = 0;
            this->tail_ = 0;
            static_assert (size > 0);
            static_assert ((size & (size - 1)) == 0);
        }

        ~SpscRingBuffer_seqcst() = default;

        bool try_pop(T& out) {
            size_t head = head_.load(std::memory_order_seq_cst);
            if (head == tail_.load(std::memory_order_seq_cst)) {
                return false;
            }

            out = memory[head & (size - 1)];
            head_.store(head + 1, std::memory_order_seq_cst);
            return true;
        }

        bool try_push(T data) {
            size_t tail = tail_.load(std::memory_order_seq_cst);
            if (tail - head_.load(std::memory_order_seq_cst) == size) {
                return false;
            }

            memory[tail & (size - 1)] = data;
            tail_.store(tail + 1, std::memory_order_seq_cst);
            return true;
        }

        bool is_empty() const {
            return (head_ == tail_);
        }

        bool is_full() const {
            return (tail_ - head_ == size);
        }

    private:
        std::atomic<size_t> head_, tail_;
        T memory[size];
};