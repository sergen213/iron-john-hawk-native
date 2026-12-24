#pragma once
// The sort of the original's C library. It does not keep the order of equal elements, and what the game does with them depends on
// the order that this very method leaves.
#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace ijh::port {
enum class PivotMoves : bool { No, Yes };  // Yes: the original's elements are larger than 4 bytes, and the middle one goes to the front
// compare(a, b) is negative, 0 or positive.
template <class T, class Compare> void sort_as_original(std::span<T> all, Compare compare, PivotMoves pivot_moves = PivotMoves::No) {
    const auto median = [&](T* a, T* b, T* c) {
        if (compare(*a, *b) > 0) {
            if (compare(*a, *c) <= 0) return a;
            return compare(*b, *c) > 0 ? b : c;
        }
        if (compare(*a, *c) >= 0) return a;
        return compare(*b, *c) > 0 ? c : b;
    };
    std::vector<std::span<T>> later;
    std::span<T> part = all;
    for (;;) {
        T* const first = part.data();
        const size_t n = part.size();
        if (n < 16) {
            // Every third element, then all of them; the first round leaves the others alone.
            if (n > 1) for (const size_t gap : {3, 1})
                for (size_t k = gap; k < n; k += gap)
                    for (size_t j = k; j > 0 && compare(first[j - gap], first[j]) > 0; j -= gap) std::swap(first[j - gap], first[j]);
            if (later.empty()) return;
            part = later.back(); later.pop_back();
            continue;
        }
        T* const last = first + (n - 1);
        T* middle = first + n / 2;
        if (n > 29) {
            T *low = first, *high = last;
            if (n > 42) {
                const size_t s = n / 8;
                low = median(low, low + s, low + 2 * s);
                middle = median(middle - s, middle, middle + s);
                high = median(high - 2 * s, high - s, high);
            }
            middle = median(low, middle, high);
        }
        if (pivot_moves == PivotMoves::Yes) { std::swap(*first, *middle); middle = first; }
        const T pivot = *middle;
        // Equal elements gather at both ends and go to the middle afterwards.
        T *low_equal = first, *low = first, *high = last, *high_equal = last;
        for (size_t left = n; left;) {
            for (; left; --left, ++low) {
                const auto order = compare(*low, pivot);
                if (order > 0) break;
                if (order == 0) std::swap(*low_equal++, *low);
            }
            for (; left; --left, --high) {
                const auto order = compare(*high, pivot);
                if (order < 0) break;
                if (order == 0) std::swap(*high, *high_equal--);
            }
            if (!left) break;
            std::swap(*low++, *high);
            if (!--left) break;
            --left; --high;
        }
        const auto end = first + n;
        const auto swap_blocks = [](T* a, T* b, ptrdiff_t count) { std::swap_ranges(a, a + count, b); };
        const ptrdiff_t front = std::min(low_equal - first, low - low_equal);
        swap_blocks(first, low - front, front);
        const ptrdiff_t back = std::min(high_equal - high, end - high_equal - 1);
        swap_blocks(low, end - back, back);
        const size_t smaller = size_t(low - low_equal), greater = size_t(high_equal - high);
        const std::span<T> at_front(first, smaller), at_back(end - greater, greater);
        if (greater < smaller) { later.push_back(at_front); part = at_back; }
        else { later.push_back(at_back); part = at_front; }
    }
}
} // namespace ijh::port
