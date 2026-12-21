#pragma once
// native/iaus/kernel/KList.h -- THE LISTS AND SORTS OF THE KERNEL SUBSET (GPU slice G5a, Docs/research/2026-12/gpu-g5-plan.md 4).
// One text runs on the host's std::vector and on the kernel's bounded lists: the text spells the vector (push_back, resize, back ...), the type says
// what a bound does. Host lists are unbounded, as they always were. A kernel list REFUSES the element past its capacity and sets its sticky
// `overflow`: never a truncation that nobody sees. The entry point that owns the lists returns false ([[nodiscard]]) and the caller refuses the
// whole result (gpu-sim-plan.md trap 4).
//   CapVec<T, N>   a bound that is a constant of the code: the storage is inside (G4c2's GenVec, moved; KGenerate.h keeps that name).
//   SpanVec<T>     a bound that comes from the job's input: the storage is the caller's. A SpanVec is a VIEW: a copy shares the elements.
//   Carver         hands out SpanVecs from one block of memory, or only measures it (no block): one function states a layout and its size.
//   Len / Count    a list's size as an int / a std::size_t: std::vector and std::span say size_t, KSpan says int (klint rule list-size).
//   Assign / Resize   true when the list now has a_n elements (always on the host), false when it refused. Ask before indexing up to a_n.
//   Sort, StableSort, StablePartition, LowerBound, HeapPush, HeapPop, Reverse   for all three compilers (klint rule std-algo refuses the std
//                  ones in a kernel file): no allocation, no recursion. Sort is not stable: its comparator must be a total order over the
//                  distinct elements, or tie only elements that are identical, so ANY correct sort gives the same array. With MFO_SORT_CHECK (the
//                  dllequiv fuzz's build) every Sort and HeapPop reports a tie between two rows that are not the same bytes.
// TO ADD a list function: here, on both list types.
#include "iaus/kernel/KCore.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace MFO::Kern {

    // An InlineVec with the spelling of the std::vector it stands for. Past N an element is REFUSED and the sticky `overflow` is set
    // (InlineVec::Push). clear() empties it and keeps the flag; Clear() (InlineVec's) drops the flag too.
    template <class T, int N>
    struct CapVec : InlineVec<T, N> {
        MFO_HD constexpr std::size_t size() const { return static_cast<std::size_t>(this->count); }
        MFO_HD constexpr T& operator[](std::size_t i) { return this->items[i]; }
        MFO_HD constexpr const T& operator[](std::size_t i) const { return this->items[i]; }
        MFO_HD constexpr const T& front() const { return this->items[0]; }
        MFO_HD constexpr T* data() { return this->items; }
        MFO_HD constexpr const T* data() const { return this->items; }
        MFO_HD constexpr void push_back(const T& v) { this->Push(v); }
        template <class... A>
        MFO_HD constexpr void emplace_back(A... a) { this->Push(T{ a... }); }
        MFO_HD constexpr void clear() { this->count = 0; }
    };

    // The vector's spelling over caller storage. A default one has no storage: it refuses everything.
    template <class T>
    struct SpanVec {
        static_assert(std::is_trivially_copyable_v<T>, "kernel element types are trivially copyable (POD rule)");
        T* items = nullptr;
        int cap = 0;
        int count = 0;
        bool overflow = false;
        constexpr SpanVec() = default;
        MFO_HD constexpr SpanVec(T* a_mem, int a_cap) : items(a_mem), cap(a_cap) {}
        MFO_HD constexpr bool Push(const T& v) {
            if (count >= cap) { overflow = true; return false; }
            items[count++] = v;
            return true;
        }
        MFO_HD constexpr void Reset() { count = 0; overflow = false; }
        MFO_HD constexpr std::size_t size() const { return static_cast<std::size_t>(count); }
        MFO_HD constexpr bool empty() const { return count == 0; }
        MFO_HD constexpr T& operator[](std::size_t i) { return items[i]; }
        MFO_HD constexpr const T& operator[](std::size_t i) const { return items[i]; }
        MFO_HD constexpr T& front() { return items[0]; }
        MFO_HD constexpr const T& front() const { return items[0]; }
        MFO_HD constexpr T& back() { return items[count - 1]; }
        MFO_HD constexpr const T& back() const { return items[count - 1]; }
        MFO_HD constexpr T* data() { return items; }
        MFO_HD constexpr const T* data() const { return items; }
        MFO_HD constexpr T* begin() { return items; }
        MFO_HD constexpr T* end() { return items + count; }
        MFO_HD constexpr const T* begin() const { return items; }
        MFO_HD constexpr const T* end() const { return items + count; }
        MFO_HD constexpr void push_back(const T& v) { Push(v); }
        template <class... A>
        MFO_HD constexpr void emplace_back(A... a) { Push(T{ a... }); }
        MFO_HD constexpr void pop_back() { --count; }
        MFO_HD constexpr void clear() { count = 0; }   // the flag stays: it is the owner's to read
        // Past the capacity both refuse and leave the list as it was.
        MFO_HD constexpr void resize(std::size_t n) {
            if (n > static_cast<std::size_t>(cap)) { overflow = true; return; }
            for (std::size_t i = size(); i < n; ++i) items[i] = T{};
            count = static_cast<int>(n);
        }
        MFO_HD constexpr void assign(std::size_t n, const T& v) {
            if (n > static_cast<std::size_t>(cap)) { overflow = true; return; }
            for (std::size_t i = 0; i < n; ++i) items[i] = v;
            count = static_cast<int>(n);
        }
    };

    // One block of memory cut into lists. With no block (Carver{}) it only counts: `used` is then the size a block must have. Out of room a list
    // gets no storage (it refuses everything) and `overflow` is set. The block starts on a 16-byte boundary.
    struct Carver {
        unsigned char* base = nullptr;
        std::size_t room = 0;
        std::size_t used = 0;
        bool overflow = false;
        template <class T>
        MFO_HD SpanVec<T> Take(int a_n) {
            static_assert(alignof(T) <= 16, "the block starts on a 16-byte boundary");
            const std::size_t at = (used + alignof(T) - 1) / alignof(T) * alignof(T);
            used = at + sizeof(T) * static_cast<std::size_t>(a_n);
            if (!base) return SpanVec<T>();
            if (used > room) { overflow = true; return SpanVec<T>(); }
            return SpanVec<T>(reinterpret_cast<T*>(base + at), a_n);
        }
    };

    template <class L>
    [[nodiscard]] MFO_HD constexpr int Len(const L& a_l) { return static_cast<int>(a_l.size()); }
    template <class L>
    [[nodiscard]] MFO_HD constexpr std::size_t Count(const L& a_l) { return static_cast<std::size_t>(a_l.size()); }
    template <class L, class V>
    [[nodiscard]] MFO_HD constexpr bool Assign(L& a_l, std::size_t a_n, const V& a_v) { a_l.assign(a_n, a_v); return Count(a_l) == a_n; }
    template <class L>
    [[nodiscard]] MFO_HD constexpr bool Resize(L& a_l, std::size_t a_n) { a_l.resize(a_n); return Count(a_l) == a_n; }

    // ── sorts and heaps ────────────────────────────────────────────────────────────────────────────────────────────────────────────────
#if defined(MFO_SORT_CHECK)
    void SortTie(const void* a_a, const void* a_b, std::size_t a_n);   // the fuzz defines it: two rows no comparator told apart, padding cleared
    template <class T, class Less>
    inline void CheckTie(const T& a_a, const T& a_b, Less a_less) {
        if (a_less(a_a, a_b) || a_less(a_b, a_a)) return;
        T x = a_a, y = a_b;
#if defined(_MSC_VER) && !defined(__clang__)
        __builtin_zero_non_value_bits(&x); __builtin_zero_non_value_bits(&y);   // klint-allow(builtin-math): the fuzz's host build only
#else
        __builtin_clear_padding(&x); __builtin_clear_padding(&y);   // klint-allow(builtin-math): the fuzz's host build only
#endif
        SortTie(&x, &y, sizeof(T));
    }
#endif

    template <class T>
    MFO_HD constexpr void Reverse(T* a_v, std::size_t a_n) {
        for (std::size_t i = 0, j = a_n; i + 1 < j; ++i) { --j; const T t = a_v[i]; a_v[i] = a_v[j]; a_v[j] = t; }
    }
    // Insertion: equal elements keep their order.
    template <class T, class Less>
    MFO_HD constexpr void StableSort(T* a_v, std::size_t a_n, Less a_less) {
        for (std::size_t i = 1; i < a_n; ++i) {
            const T x = a_v[i];
            std::size_t j = i;
            for (; j > 0 && a_less(x, a_v[j - 1]); --j) a_v[j] = a_v[j - 1];
            a_v[j] = x;
        }
    }
    // A max-heap under a_less, as std::push_heap / pop_heap keep it. HeapPush: the last element is the new one. HeapPop: the top goes to the last
    // place, the rest is a heap again (the caller pops the back).
    template <class T, class Less>
    MFO_HD constexpr void SiftDown(T* a_v, std::size_t a_at, std::size_t a_n, Less a_less) {
        const T x = a_v[a_at];
        std::size_t i = a_at;
        for (std::size_t c = 2 * i + 1; c < a_n; c = 2 * i + 1) {
            if (c + 1 < a_n && a_less(a_v[c], a_v[c + 1])) ++c;
            if (!a_less(x, a_v[c])) break;
            a_v[i] = a_v[c];
            i = c;
        }
        a_v[i] = x;
    }
    template <class T, class Less>
    MFO_HD constexpr void HeapPush(T* a_v, std::size_t a_n, Less a_less) {
        if (a_n < 2) return;
        const T x = a_v[a_n - 1];
        std::size_t i = a_n - 1;
        for (; i > 0; i = (i - 1) / 2) {
            const std::size_t up = (i - 1) / 2;
            if (!a_less(a_v[up], x)) break;
            a_v[i] = a_v[up];
        }
        a_v[i] = x;
    }
    template <class T, class Less>
    MFO_HD constexpr void HeapPop(T* a_v, std::size_t a_n, Less a_less) {
        if (a_n < 2) return;
        const T top = a_v[0];
        a_v[0] = a_v[a_n - 1];
        a_v[a_n - 1] = top;
        SiftDown(a_v, 0, a_n - 1, a_less);
#if defined(MFO_SORT_CHECK)
        CheckTie(top, a_v[0], a_less);   // klint-allow(hd-call): the fuzz's host build only
#endif
    }
    // Insertion up to 16 elements, else a heap sort. See the head: ties only between identical elements.
    template <class T, class Less>
    MFO_HD constexpr void Sort(T* a_v, std::size_t a_n, Less a_less) {
        if (a_n <= 16) StableSort(a_v, a_n, a_less);
        else {
            for (std::size_t i = a_n / 2; i-- > 0;) SiftDown(a_v, i, a_n, a_less);
            for (std::size_t n = a_n; n > 1; --n) { const T top = a_v[0]; a_v[0] = a_v[n - 1]; a_v[n - 1] = top; SiftDown(a_v, 0, n - 1, a_less); }
        }
#if defined(MFO_SORT_CHECK)
        for (std::size_t i = 1; i < a_n; ++i) CheckTie(a_v[i - 1], a_v[i], a_less);   // klint-allow(hd-call): the fuzz's host build only
#endif
    }
    // The elements a_keep accepts first, each side in its order. a_tmp: room for a_n elements. Returns how many were accepted.
    template <class T, class Keep>
    MFO_HD constexpr std::size_t StablePartition(T* a_v, std::size_t a_n, T* a_tmp, Keep a_keep) {
        std::size_t k = 0, r = 0;
        for (std::size_t i = 0; i < a_n; ++i) { if (a_keep(a_v[i])) a_v[k++] = a_v[i]; else a_tmp[r++] = a_v[i]; }
        for (std::size_t i = 0; i < r; ++i) a_v[k + i] = a_tmp[i];
        return k;
    }
    // The first index whose element is not less than a_key (a_v sorted by a_less(element, key)).
    template <class T, class Key, class Less>
    [[nodiscard]] MFO_HD constexpr std::size_t LowerBound(const T* a_v, std::size_t a_n, const Key& a_key, Less a_less) {
        std::size_t lo = 0;
        for (std::size_t n = a_n; n > 0;) { const std::size_t half = n / 2; if (a_less(a_v[lo + half], a_key)) { lo += half + 1; n -= half + 1; } else n = half; }
        return lo;
    }

}
