# C++ Memory Model & Correctness Proof

## 1. Why `relaxed` Is Not Enough

In `SpscRingBuffer_full`, only the producer ever writes to `tail_` and only the consumer ever writes to `head_`. However, the backing array `memory[size]` is **non-atomic and shared** between both threads:

* In `try_push`, the producer writes `memory[tail & (size - 1)] = data` and then publishes `tail_.store(tail + 1, ...)`.
* In `try_pop`, the consumer reads `memory[head & (size - 1)]` and then publishes `head_.store(head + 1, ...)`.

If those stores and loads used `std::memory_order_relaxed`, the compiler or CPU would be free to reorder `tail_.store(tail + 1)` **before** `memory[tail & (size - 1)] = data`. The consumer could then observe the updated `tail_` and read uninitialized or stale data from `memory`—a classic data race (undefined behavior in C++).

---

## 2. The Two `synchronizes-with` Pairs (Happens-Before Proof)

Correctness relies on two `release` → `acquire` chains:

### Pair A: Producer → Consumer (`tail_`)
1. **Producer (`try_push`):**
   `memory[tail & (size - 1)] = data;` is sequenced-before `tail_.store(tail + 1, std::memory_order_release);`.
2. **Synchronization:**
   When the consumer's `cached_tail = tail_.load(std::memory_order_acquire);` reads that stored value (or a later one), the producer's `release` store **synchronizes-with** the consumer's `acquire` load.
3. **Consumer (`try_pop`):**
   The `acquire` load is sequenced-before `out = memory[head & (size - 1)];`.

By transitivity, the producer's write to `memory[slot]` **happens-before** the consumer's read from `memory[slot]`.

### Pair B: Consumer → Producer (`head_`)
1. **Consumer (`try_pop`):**
   `out = memory[head & (size - 1)];` is sequenced-before `head_.store(head + 1, std::memory_order_release);`.
2. **Synchronization:**
   When the producer's `cached_head = head_.load(std::memory_order_acquire);` reads that stored value, the consumer's `release` store **synchronizes-with** the producer's `acquire` load.
3. **Producer (`try_push`):**
   The `acquire` load is sequenced-before the producer reusing and overwriting that same slot in `memory`.

By transitivity, the consumer's read of `memory[slot]` **happens-before** the producer overwrites that slot.

*(Note: even when the fast path uses `cached_tail` or `cached_head` without issuing a new atomic load, the previous `acquire` load already established `happens-before` for all slots up to `cached_tail` / `cached_head`.)*

---

## 3. Why `relaxed` Is Safe for Your Own Index

* `try_push` loads `tail_` with `std::memory_order_relaxed` because **only the producer** ever writes to `tail_`.
* `try_pop` loads `head_` with `std::memory_order_relaxed` because **only the consumer** ever writes to `head_`.

A thread always sees its own prior writes in program order, so no cross-thread synchronization is needed to read your own index.

---

## 4. Why `seq_cst` Is Unnecessary (and Why x86 Hides Bugs)

* **x86-64 (TSO — Total Store Order):** Hardware already preserves store-store and load-load ordering, so `acquire` and `release` compile to plain `mov` instructions (only preventing **compiler** reordering). By contrast, `std::memory_order_seq_cst` forces a full memory barrier (`xchg` / `mfence`) on stores—which explains why `seqcst` was ~14× slower than `full` in the 2-core benchmark (`1.35 s` vs `0.0937 s`).
* **Why ThreadSanitizer (TSan) matters on x86:** Because x86 hardware is strongly ordered, changing `release` to `relaxed` will often still pass at runtime on an x86 laptop, silently hiding a bug that would corrupt data on weakly ordered CPUs (such as ARM / Apple Silicon) or under aggressive compiler optimizations. TSan detects the missing happens-before edge regardless of hardware strength.
