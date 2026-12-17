#include <iostream>

template <typename T, size_t size>
class SpscRingBuffer_seq {

    public:

        SpscRingBuffer_seq() {
            static_assert((size & (size - 1)) == 0);
            static_assert(size > 0);

            this->head_ = 0;
            this->tail_ = 0;
        }

        ~SpscRingBuffer_seq() = default;

        bool try_push(T data) {
            if (tail_ - cached_head == size) {
                cached_head = head_;
                if (tail_ - head_ == size) {
                    return false;
                }
            }

            memory[tail_ & (size - 1)] = data;
            ++tail_;
            return true;
        }

        bool try_pop(T& out) {
            if (head_ == cached_tail) {
                cached_tail = tail_;
                if (tail_ == head_) {
                    return false;
                }
            }

            out = memory[head_ & (size - 1)];
            ++head_;
            return true;
        }

        bool is_full() const {
            return (tail_ - head_ == size);
        }

        bool is_empty() const {
            return (tail_ == head_);
        }


    private:
       alignas(64) size_t head_; // aligning such that all indexes can share a cache line, maximise hits
       size_t tail_;
       size_t cached_tail = 0;
       size_t cached_head = 0;
       alignas(64) T memory[size];
};