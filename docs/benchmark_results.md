# Benchmark Results & Analysis

## 1. Test Environment & Methodology

* **Platform / Compiler:** Windows, MSVC (`/O2`, Release, `NDEBUG` defined, C++20)
* **Buffer Capacity:** `kBufferSize = 2048` (`2 << 10`) `int` slots
* **Throughput Workload:** `10,000,000` items per run (`2` untimed warmup runs + `5` timed runs averaged)
* **Thread Pinning (`SetThreadAffinityMask`):**
  * **`one_core`:** Producer and consumer both pinned to core `0` (`(0, 0)`), yielding with `std::this_thread::yield()` on spin-wait.
  * **`two_core`:** Producer pinned to core `0`, consumer pinned to core `2` (`(0, 2)`, separate physical cores), spin-waiting with `_mm_pause()`.
* **Single-Threaded Baseline (`seq`):** Pushes and pops in `1,024`-item batches with a data-dependent accumulator (`volatile` sink) so `/O2` cannot scalar-replace the ring buffer or fold the loop.
* **Ping-Pong Latency:** `100,000` round-trips (`1,000` warmup discarded) across two `SpscRingBuffer_full` queues pinned to cores `(0, 2)`, reporting `RTT / 2` in nanoseconds.

---

## 2. Throughput & Ablation Results (10M Items)

![Ablation Comparison](ablation_comparison.png)

### Two-Core Results (`(0, 2)`, `_mm_pause()`)

| Variant | Avg Time (s) | Throughput (M items/s) | Slowdown vs. `full` | What It Isolates |
| :--- | :---: | :---: | :---: | :--- |
| `seq` (1 thread) | `0.0672` | `148.8` | `0.72×` | Single-core L1 cache ceiling (no atomics, no cross-core coherence) |
| **`full`** | **`0.0937`** | **`106.7`** | **`1.00×`** | `acquire`/`release` + `alignas(64)` + cached indices |
| `nocache` | `0.162` | `61.7` | `1.73×` | Cost of loading remote atomic index on every op |
| `noalign` | `0.244` | `41.0` | `2.60×` | **False sharing** (`tail_` and `head_` on same 64B cache line) |
| `mutex` | `1.25` | `8.0` | `13.3×` | `std::mutex` + `relaxed` atomics |
| `seqcst` | `1.35` | `7.4` | `14.4×` | Full `seq_cst` barriers (`xchg`/`mfence`) on every load/store |
| `lockcost` | `1.41` | `7.1` | `15.0×` | `std::mutex` + `acquire`/`release` atomics inside the lock |

### One-Core Results (`(0, 0)`, `std::this_thread::yield()`)

| Variant | Avg Time (s) | Throughput (M items/s) |
| :--- | :---: | :---: |
| `seq` | `0.049` | `204.1` |
| `noalign` | `0.116` | `86.2` |
| `nocache` | `0.117` | `85.5` |
| `full` | `0.140` | `71.4` |
| `seqcst` | `0.347` | `28.8` |
| `mutex` | `0.804` | `12.4` |
| `lockcost` | `1.00` | `10.0` |

### Key Takeaways
1. **False sharing is the #1 lock-free killer (`noalign` = 2.6× slower on 2 cores):** Removing `alignas(64)` drops throughput from `106.7M/s` to `41.0M/s`.
2. **Index caching gives a 1.73× speedup (`nocache` = `0.162 s` vs `full` = `0.0937 s`):** Avoiding remote atomic reads on the fast path substantially reduces cross-core coherence traffic.
3. **`acquire`/`release` beats `seq_cst` by ~14× (`0.0937 s` vs `1.35 s`):** Avoiding unnecessary `seq_cst` fences brings 2-core throughput within ~1.4–1.9× of the single-core L1 ceiling (`seq`).
4. **Why `one_core` masks false sharing and lock contention:** When both threads share core `0`, they share a single L1 cache (zero cross-core MESI invalidations, so `noalign` pays no penalty) and `producer` fills 2,048 items uncontended before yielding. Only `full` achieves faster absolute throughput on **2 cores** (`0.0937 s` vs `0.140 s`).

---

## 3. Ping-Pong Latency (`SpscRingBuffer_full`, Cores `0` & `2`)

![Ping-Pong Latency](pingpong_latency.png)

| Percentile | One-Way Latency (ns) |
| :--- | :---: |
| **p50** | `150 ns` |
| **p90** | `150 ns` |
| **p99** | `250 ns` |
| **p99.9** | `500 ns` |
| **max** | `1,617,300 ns` (1.62 ms, OS preemption outlier) |

*(Note: When `std::this_thread::yield()` was mistakenly used inside `run_pingpong` instead of `_mm_pause()`, kernel scheduler wakeups spiked `p99` from `250 ns` to `830,700 ns` and `p99.9` to `3,778,100 ns`—demonstrating why low-latency queues spin in user space rather than yielding to the OS.)*
