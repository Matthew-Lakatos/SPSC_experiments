# SPSC Ring Buffer Design

## 1. Overview

`SpscRingBuffer_full<T, size>` is a bounded, wait-free/lock-free Single-Producer, Single-Consumer (SPSC) ring buffer. Because at most one thread ever produces (`try_push`) and at most one thread ever consumes (`try_pop`), it avoids locks and compare-and-swap (`CAS`) retry loops entirely.

---

## 2. Cache-Line Layout & False-Sharing Elimination

CPU cores transfer memory in **64-byte cache lines** rather than individual variables. If `tail_` (written by the producer) and `head_` (written by the consumer) sit on the same 64-byte cache line, every write by one core invalidates the other core's cache line (**false sharing**).

`SpscRingBuffer_full` isolates the producer hot path, consumer hot path, and backing array onto separate 64-byte cache lines using `alignas(64)`:

```text
Offset 0   [ tail_ (atomic<size_t>, 8B) | cached_head (size_t, 8B) | 48B padding ]  <-- Producer cache line
Offset 64  [ head_ (atomic<size_t>, 8B) | cached_tail (size_t, 8B) | 48B padding ]  <-- Consumer cache line
Offset 128 [ memory[0 ... size - 1]                                              ]  <-- Backing ring storage
```

* **`cached_head` intentionally shares a cache line with `tail_`** (and `cached_tail` with `head_`) because only the producer touches `cached_head`, and only the consumer touches `cached_tail`.
* **`memory` also has `alignas(64)`** so `memory[0]` does not land inside `head_`'s 64-byte cache line.

---

## 3. Monotonic Indices & Power-of-2 Bitmasking

* **Compile-time power-of-2 enforcement:**
  `static_assert(size > 0)` and `static_assert((size & (size - 1)) == 0)` guarantee `size` is a power of 2.
* **Bitwise wrap-around:**
  Instead of an expensive integer division (`% size`), indexing uses `index & (size - 1)`, which is a single-cycle bitwise `AND`.
* **Monotonic unsigned counters:**
  `head_` and `tail_` are `std::atomic<size_t>` counters that increment monotonically without wrapping on each step. Empty is `head == tail` and full is `tail - head == size`, allowing all `size` slots to be used (rather than wasting one slot).

---

## 4. Index Caching (Fast Path vs. Slow Path)

Reading the other thread's atomic index (`head_` in `try_push`, `tail_` in `try_pop`) touches a cache line owned by the remote core.

Because `head_` and `tail_` only move forward:
* **Fast path:** `try_push` checks `tail - cached_head == size`. As long as the cached value indicates free space, the producer **never reads `head_`** at all.
* **Slow path:** Only when `tail - cached_head == size` (the buffer *looks* full) does `try_push` refresh `cached_head = head_.load(std::memory_order_acquire)` and re-check.
* `try_pop` uses the exact mirror with `cached_tail` and `tail_.load(std::memory_order_acquire)`.

---

## 5. Comparison with `rigtorp::SPSCQueue`

This implementation focuses on isolating the core concurrency and cache-line mechanics over POD/default-constructible types (`int`). Production libraries such as `rigtorp::SPSCQueue` add several C++ engineering features on top:

| Feature | This Implementation | `rigtorp::SPSCQueue` |
| :--- | :--- | :--- |
| **Storage lifetime** | `T memory[size]` (default-constructs all slots up front) | Uninitialized raw storage + placement `new` / `std::destroy_at` (supports non-default-constructible & move-only types) |
| **Allocation** | Fixed-size member array inside the object | Heap-allocated buffer (avoids stack overflow for large capacities) |
| **Zero-copy read** | `try_pop(T& out)` copies/assigns out | `front()` + `pop()` allows in-place inspection without copying `T` |
| **Copy safety** | Default | Explicitly deletes copy/move constructors (`= delete`) |
