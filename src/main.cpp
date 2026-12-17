#include <algorithm>
#include <cassert>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <queue>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <windows.h>
#include <intrin.h>
#include <stdexcept>
#include <string>
#include <filesystem>
#include <vector>
#include "spsc_ring_buffer_full.cpp"
#include "spsc_ring_buffer_noalign.cpp"
#include "spsc_ring_buffer_nocache.cpp"
#include "spsc_ring_buffer_seq.cpp"
#include "spsc_ring_buffer_seq_cst.cpp"
#include "spsc_ring_buffer_mutex.cpp"
#include "spsc_ring_buffer_lockcost.cpp"

void pin_thread(int core_id) {
    DWORD_PTR mask = 1ULL << core_id;
    if (SetThreadAffinityMask(GetCurrentThread(), mask) == 0) {
        std::cerr << "Warning: failed to pin thread to core " << core_id << "\n";
    }
}

template <typename Queue>
std::vector<double> run_pingpong(int num_items = 100'000, int core_a = 0, int core_b = 2) {
    constexpr int kWarmup = 1'000;
    Queue q_ping, q_pong;
    std::vector<double> latencies(num_items - kWarmup);

    std::thread ping([&q_ping, &q_pong, &latencies, num_items, core_a]() {
        pin_thread(core_a);
        int val = 0;
        for (int i = 0; i < num_items; ++i) {
            auto t0 = std::chrono::steady_clock::now();
            while (!q_ping.try_push(i)) {
                _mm_pause();
            }
            while (!q_pong.try_pop(val)) {
                _mm_pause();
            }
            auto t1 = std::chrono::steady_clock::now();
            double elapsed_ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / 2.0;
            if (i >= kWarmup) {
                latencies[i - kWarmup] = elapsed_ns;
            }
        }
    });

    std::thread pong([&q_ping, &q_pong, num_items, core_b]() {
        pin_thread(core_b);
        int val = 0;
        for (int i = 0; i < num_items; ++i) {
            while (!q_ping.try_pop(val)) {
                _mm_pause();
            }
            while (!q_pong.try_push(val)) {
                _mm_pause();
            }
        }
    });

    if (ping.joinable()) {
        ping.join();
    }
    if (pong.joinable()) {
        pong.join();
    }

    return latencies;
}

template <typename Queue>
double run_ablation(int num_items = 100'000'000, int producer_core = 0, int consumer_core = 2) {

    Queue queue;
    const bool same_core = (producer_core == consumer_core);

    auto begin = std::chrono::steady_clock::now();

    std::thread producer([&queue, num_items, producer_core, same_core]() {
        pin_thread(producer_core);
        for (int i = 0; i < num_items; ++i) {
            while (!queue.try_push(i)) {
                if (same_core) {
                    std::this_thread::yield();
                } else {
                    _mm_pause();
                }
            } // spinning
        }
    });

    std::thread consumer([&queue, num_items, consumer_core, same_core]() {
        pin_thread(consumer_core);
        int val = 0;
        for (int i = 0; i < num_items; ++i) {
            while (!queue.try_pop(val)) {
                if (same_core) {
                    std::this_thread::yield();
                } else {
                    _mm_pause();
                }
            } // spinning
            assert(val == i); // make sure reads are all correct
        }
        });

        if (producer.joinable()) {
            producer.join();
        }
        if (consumer.joinable()) {
            consumer.join();
        }

    auto end = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(end - begin).count();
}

template <typename Queue>
double run_seq(int num_items = 100'000'000) {
    Queue queue;
    constexpr int kBatch = 1024;

    auto begin = std::chrono::steady_clock::now();

    long long sum = 0;
    int val = 0;
    for (int base = 0; base < num_items; base += kBatch) {
        int end_i = (std::min)(base + kBatch, num_items);
        for (int i = base; i < end_i; ++i) {
            queue.try_push(i);
        }
        for (int i = base; i < end_i; ++i) {
            queue.try_pop(val);
            sum += val ^ static_cast<int>(sum & 1);
            assert(val == i);
        }
    }

    auto end = std::chrono::steady_clock::now();
    volatile long long sink = sum; // force compiler to execute full loop
    (void)sink;
    return std::chrono::duration<double>(end - begin).count();
}

struct result {
    double avg;
    std::vector<double> runs;
};

template <typename fn>
result multirun(fn&& func, int kruns = 5, const std::string& label = "") {
    if (!label.empty()) {
        std::cout << "Running " << label << "..." << std::endl;
    }

    double avg = 0;
    std::vector<double> runs;

    // discard results
    for (int i = 0; i < 2; ++i) {
        double disc_res = func();
    }
    // full run
    for (int i = 0; i < kruns; ++i) {
        double res = func();
        runs.emplace_back(res);
        avg += res;
    }
    avg /= static_cast<double>(kruns);
    return result{avg, runs};

}

int print_all(std::vector<std::pair<result, std::string>> times, std::string cores = "one_core", int kruns = 5) {

    std::ofstream file("benchmark_results.txt", std::ios::app);

    if (!file.is_open()) {
        std::cout << "file could not be opened...";
        return -1;
    }
    
    std::sort(times.begin(), times.end(), [](const auto& a, const auto& b) {
        return a.first.avg < b.first.avg;
    });

    std::cout << cores << " results:\n" << std::setprecision(10);
    file << cores << " results:\n" << std::setprecision(10);
    std::cout << "Time rankings of ablations:\n" << std::setprecision(3);
    file << "Time rankings of ablations:\n" << std::setprecision(3);
    for (auto& entry : times) {

        std::cout << std::left << std::setw(10) << std::setprecision(3) << entry.second << " (average of " << kruns << ") : " << entry.first.avg << std::endl;
        file << std::left << std::setw(10) << std::setprecision(3) << entry.second << " (average of " << kruns << ") : " << entry.first.avg << std::endl;

        for (int index = 0; index < kruns; ++index) {
            std::cout << std::left << std::setprecision(3) << "Run " << index + 1 << ": " << entry.first.runs[index] << "\n";
            file << std::left << std::setprecision(3) << "Run " << index + 1 << ": " << entry.first.runs[index] << "\n";
        }

        std::sort(entry.first.runs.begin(), entry.first.runs.end(), [](const auto& a, const auto& b) {
            return a < b;
        });

        for (int index = 0; index < kruns; ++index) {
            std::cout << std::left << std::setprecision(3) << "Fastest " << index + 1 << ": " << entry.first.runs[index] << "\n";
            file << std::left << std::setprecision(3) << "Fastest " << index + 1 << ": " << entry.first.runs[index] << "\n";
        }

        file << '\n';
        std::cout << '\n';
    }
    file.close();

    return 0;

}


int main() {

    constexpr size_t kBufferSize = 2 << 10;
    constexpr int kNumItems = 10'000'000;
    constexpr int kruns = 5;

    // Clear output file once at start
    {
        std::ofstream clear_file("benchmark_results.txt", std::ios::trunc);
    }

    std::vector<std::pair<result, std::string>> times_ONECORE = {
        {multirun([&]() {return run_ablation<SpscRingBuffer_full<int, kBufferSize>>(kNumItems, 0, 0); }, kruns, "one_core: full"), "full"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_noalign<int, kBufferSize>>(kNumItems, 0, 0); }, kruns, "one_core: noalign"), "noalign"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_nocache<int, kBufferSize>>(kNumItems, 0, 0); }, kruns, "one_core: nocache"), "nocache"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_seqcst<int, kBufferSize>>(kNumItems, 0, 0); }, kruns, "one_core: seqcst"), "seqcst"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_lockcost<int, kBufferSize>>(kNumItems, 0, 0); }, kruns, "one_core: lockcost"), "lockcost"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_mutex<int, kBufferSize>>(kNumItems, 0, 0); }, kruns, "one_core: mutex"), "mutex"},
        {multirun([&]() {pin_thread(0); return run_seq<SpscRingBuffer_seq<int, kBufferSize>>(kNumItems); }, kruns, "one_core: seq"), "seq"},
    };

    std::vector<std::pair<result, std::string>> times_TWOCORE = {
        {multirun([&]() {return run_ablation<SpscRingBuffer_full<int, kBufferSize>>(kNumItems, 0, 2); }, kruns, "two_core: full"), "full"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_noalign<int, kBufferSize>>(kNumItems, 0, 2); }, kruns, "two_core: noalign"), "noalign"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_nocache<int, kBufferSize>>(kNumItems, 0, 2); }, kruns, "two_core: nocache"), "nocache"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_seqcst<int, kBufferSize>>(kNumItems, 0, 2); }, kruns, "two_core: seqcst"), "seqcst"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_lockcost<int, kBufferSize>>(kNumItems, 0, 2); }, kruns, "two_core: lockcost"), "lockcost"},
        {multirun([&]() {return run_ablation<SpscRingBuffer_mutex<int, kBufferSize>>(kNumItems, 0, 2); }, kruns, "two_core: mutex"), "mutex"},
        {multirun([&]() {pin_thread(0); return run_seq<SpscRingBuffer_seq<int, kBufferSize>>(kNumItems); }, kruns, "two_core: seq"), "seq"},
    };



    if (print_all(times_ONECORE, "one_core", kruns) != 0) {
        std::cout << "results for one cpu core could not be saved..." << std::endl;
    }
    if (print_all(times_TWOCORE, "two_core", kruns) != 0) {
        std::cout << "results for two cpu cores could not be saved..." << std::endl;
    }



    std::vector<double> result = run_pingpong<SpscRingBuffer_full<int, kBufferSize>>();
    std::sort(result.begin(), result.end());

    std::ofstream file("benchmark_results.txt", std::ios::app);

    std::cout << std::left << std::setprecision(12)
              << "p50:   " << result[static_cast<size_t>(result.size() * 0.5)] << " ns\n"
              << "p90:   " << result[static_cast<size_t>(result.size() * 0.9)] << " ns\n"
              << "p99:   " << result[static_cast<size_t>(result.size() * 0.99)] << " ns\n"
              << "p99.9: " << result[static_cast<size_t>(result.size() * 0.999)] << " ns\n"
              << "max time: " << *std::max_element(result.begin(), result.end()) << " ns\n";
    file << std::left << std::setprecision(12)
              << "p50:   " << result[static_cast<size_t>(result.size() * 0.5)] << " ns\n"
              << "p90:   " << result[static_cast<size_t>(result.size() * 0.9)] << " ns\n"
              << "p99:   " << result[static_cast<size_t>(result.size() * 0.99)] << " ns\n"
              << "p99.9: " << result[static_cast<size_t>(result.size() * 0.999)] << " ns\n"
              << "max time: " << *std::max_element(result.begin(), result.end()) << " ns\n";

    std::cout << "Ping-pong results saved to benchmark_results.txt ...";

    file.close();

    return 0;

}