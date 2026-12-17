#include <cassert>
#include <iostream>
#include <thread>
#include "../src/spsc_ring_buffer_full.cpp"

int main() {
    constexpr size_t kBufferSize = 1 << 10;
    constexpr int kNumItems = 1'000'000;

    SpscRingBuffer_full<int, kBufferSize> queue;

    std::thread producer([&]() {
        for (int i = 0; i < kNumItems; ++i) {
            while (!queue.try_push(i)) {}
        }
    });

    std::thread consumer([&]() {
        int val = 0;
        for (int i = 0; i < kNumItems; ++i) {
            while (!queue.try_pop(val)) {}
            assert(val == i);
        }
    });

    producer.join();
    consumer.join();

    std::cout << "TSan test passed (" << kNumItems << " items)\n";
    return 0;
}
