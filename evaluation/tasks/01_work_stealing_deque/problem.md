# Task 01: Implement Lock-Free Chase-Lev Work-Stealing Deque

Implement `WorkStealingDeque<T>` in `solution.hpp`.

## Requirements
1. Owner thread methods (single-thread only):
   - `void push(T* item)` — pushes at the bottom (LIFO end), dynamically growing the backing buffer when full.
   - `T* pop()` — pops from the bottom (LIFO end); returns `nullptr` if empty.
2. Concurrent thief method (any number of threads):
   - `T* steal()` — steals from the top (FIFO end); returns `nullptr` if empty or lost CAS race.
3. `std::size_t approx_size() const noexcept` and `bool empty() const noexcept`.
4. Zero lost items, zero duplicate items, and safe concurrent growth (old buffers must not be freed while thieves may still read them).
