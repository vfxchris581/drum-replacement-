// Wait-free single-producer / single-consumer queue with fixed capacity.
// Used to pass hit events and display data from the audio thread to the UI,
// and retired objects from the audio thread to the message thread.
#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

namespace dre
{

template <typename T>
class SpscQueue
{
public:
    explicit SpscQueue (size_t capacity = 1024) { resize (capacity); }

    // Not thread safe: call before use.
    void resize (size_t capacity)
    {
        buf.assign (capacity + 1, T {});
        head.store (0); tail.store (0);
    }

    bool push (const T& v) noexcept
    {
        const size_t t = tail.load (std::memory_order_relaxed);
        const size_t n = next (t);
        if (n == head.load (std::memory_order_acquire)) return false; // full
        buf[t] = v;
        tail.store (n, std::memory_order_release);
        return true;
    }

    bool pop (T& out) noexcept
    {
        const size_t h = head.load (std::memory_order_relaxed);
        if (h == tail.load (std::memory_order_acquire)) return false;
        out = buf[h];
        head.store (next (h), std::memory_order_release);
        return true;
    }

    bool empty() const noexcept { return head.load() == tail.load(); }

private:
    size_t next (size_t i) const noexcept { return (i + 1) % buf.size(); }
    std::vector<T> buf;
    std::atomic<size_t> head { 0 }, tail { 0 };
};

} // namespace dre
