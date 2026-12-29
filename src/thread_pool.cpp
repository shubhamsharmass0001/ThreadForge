#include "threadforge/thread_pool.hpp"

#include <algorithm>
#include <limits>

namespace threadforge {

namespace {

thread_local ThreadPool* tls_current_pool = nullptr;
thread_local std::size_t tls_worker_index = std::numeric_limits<std::size_t>::max();

struct ScopeExit {
    std::function<void()> fn;
    explicit ScopeExit(std::function<void()> f) : fn(std::move(f)) {}
    ~ScopeExit() {
        if (fn) {
            fn();
        }
    }
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
};

PoolConfig normalize_config(PoolConfig cfg) {
    if (cfg.min_workers == 0) {
        const auto hw = std::thread::hardware_concurrency();
        cfg.min_workers = hw == 0 ? 1 : static_cast<std::size_t>(hw);
    }
    if (cfg.max_workers == 0) {
        cfg.max_workers = cfg.min_workers;
    }
    if (cfg.max_workers < cfg.min_workers) {
        throw std::invalid_argument("PoolConfig: max_workers must be >= min_workers");
    }
    if (cfg.initial_deque_capacity < 16) {
        cfg.initial_deque_capacity = 16;
    }
    if (cfg.scale_up_threshold == 0) {
        cfg.scale_up_threshold = 1;
    }
    return cfg;
}

std::uint64_t to_ns(Duration d) noexcept {
    if (d <= Duration::zero()) {
        return 0;
    }
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(d).count());
}

} // namespace

ThreadPool::ThreadPool(std::size_t worker_count, SchedulingPolicy policy)
    : ThreadPool([&]() {
          if (worker_count == 0) {
              throw std::invalid_argument("ThreadPool: worker_count must be at least 1");
          }
          PoolConfig cfg;
          cfg.min_workers = worker_count;
          cfg.max_workers = worker_count;
          cfg.policy = policy;
          return cfg;
      }()) {}

ThreadPool::ThreadPool(PoolConfig config)
    : config_(normalize_config(std::move(config))),
      global_queue_(config_.policy, config_.aging),
      metrics_(config_.enable_latency_tracking) {
    min_workers_.store(config_.min_workers, std::memory_order_relaxed);
    max_workers_.store(config_.max_workers, std::memory_order_relaxed);

    // Pre-allocate all max_workers slots so WorkStealing thieves can safely
    // index slots_ concurrently while dynamic resizing spawns or retires workers.
    slots_.reserve(config_.max_workers);
    for (std::size_t i = 0; i < config_.max_workers; ++i) {
        slots_.push_back(std::make_unique<WorkerSlot>(i, config_.initial_deque_capacity));
    }

    std::lock_guard lock(queue_mutex_);
    for (std::size_t i = 0; i < config_.min_workers; ++i) {
        spawn_worker_locked(i);
    }
}

ThreadPool::~ThreadPool() { shutdown(config_.shutdown_mode); }

bool ThreadPool::is_current_worker() const noexcept {
    return tls_current_pool == this && tls_worker_index < slots_.size();
}

void ThreadPool::spawn_worker_locked(std::size_t slot_index) {
    auto& slot = *slots_[slot_index];
    slot.retired.store(false, std::memory_order_relaxed);
    slot.active.store(true, std::memory_order_release);
    live_workers_.fetch_add(1, std::memory_order_release);
    slot.thread = detail::JoinableThread([this, slot_index]() { worker_loop(slot_index); });
}

void ThreadPool::maybe_scale_up_locked() {
    const std::size_t live = live_workers_.load(std::memory_order_acquire);
    const std::size_t max_w = max_workers_.load(std::memory_order_acquire);
    if (live >= max_w || stop_requested_.load(std::memory_order_acquire)) {
        return;
    }

    const std::size_t queued = global_queue_size_.load(std::memory_order_relaxed) +
                               local_queue_size_.load(std::memory_order_relaxed);
    const std::size_t threshold = std::max<std::size_t>(1, live) * config_.scale_up_threshold;
    if (queued < threshold) {
        return;
    }

    const auto now = Clock::now();
    if (last_scale_up_.time_since_epoch().count() != 0 &&
        now - last_scale_up_ < config_.scale_up_cooldown) {
        return;
    }

    for (std::size_t i = 0; i < max_w; ++i) {
        if (!slots_[i]->active.load(std::memory_order_acquire) &&
            !slots_[i]->retired.load(std::memory_order_acquire) &&
            !slots_[i]->thread.joinable()) {
            spawn_worker_locked(i);
            last_scale_up_ = now;
            break;
        }
    }
}

bool ThreadPool::push_node(std::unique_ptr<detail::TaskNode> node) {
    node->sequence = sequence_counter_.fetch_add(1, std::memory_order_relaxed);

    // Fast lock-free path for nested submissions inside a WorkStealing worker.
    if (config_.policy == SchedulingPolicy::WorkStealing && is_current_worker() &&
        config_.max_queue_size == 0 && !cancel_queued_on_stop_.load(std::memory_order_acquire)) {
        in_flight_.fetch_add(1, std::memory_order_acq_rel);
        metrics_.on_submitted();
        const auto depth = local_queue_size_.fetch_add(1, std::memory_order_relaxed) + 1 +
                           global_queue_size_.load(std::memory_order_relaxed);
        metrics_.observe_queue_depth(depth);

        slots_[tls_worker_index]->deque.push(node.release());
        std::atomic_thread_fence(std::memory_order_seq_cst);

        if (waiting_workers_.load(std::memory_order_seq_cst) > 0) {
            {
                std::lock_guard lock(queue_mutex_);
                if (live_workers_.load(std::memory_order_relaxed) <
                    max_workers_.load(std::memory_order_relaxed)) {
                    maybe_scale_up_locked();
                }
            }
            work_cv_.notify_one();
        } else if (live_workers_.load(std::memory_order_relaxed) <
                   max_workers_.load(std::memory_order_relaxed)) {
            std::lock_guard lock(queue_mutex_);
            maybe_scale_up_locked();
        }
        return true;
    }

    std::unique_ptr<detail::TaskNode> discarded;
    std::vector<detail::JoinableThread> to_join;
    bool should_notify = false;

    {
        std::unique_lock lock(queue_mutex_);

        if (!retired_slot_indices_.empty()) {
            for (std::size_t idx : retired_slot_indices_) {
                auto& slot = *slots_[idx];
                if (slot.retired.load(std::memory_order_acquire) && slot.thread.joinable()) {
                    to_join.push_back(std::move(slot.thread));
                    slot.retired.store(false, std::memory_order_relaxed);
                }
            }
            retired_slot_indices_.clear();
        }

        const bool stopped = stop_requested_.load(std::memory_order_acquire);
        const bool cancel_mode = cancel_queued_on_stop_.load(std::memory_order_acquire);
        if (cancel_mode || (stopped && !is_current_worker())) {
            metrics_.on_rejected();
            return false;
        }

        if (config_.max_queue_size > 0) {
            auto total_queued = [this]() {
                return global_queue_size_.load(std::memory_order_relaxed) +
                       local_queue_size_.load(std::memory_order_relaxed);
            };

            if (total_queued() >= config_.max_queue_size) {
                switch (config_.backpressure) {
                case BackpressurePolicy::Block:
                    not_full_cv_.wait(lock, [this, &total_queued]() {
                        return stop_requested_.load(std::memory_order_acquire) ||
                               total_queued() < config_.max_queue_size;
                    });
                    if (stop_requested_.load(std::memory_order_acquire) && !is_current_worker()) {
                        metrics_.on_rejected();
                        return false;
                    }
                    break;
                case BackpressurePolicy::Reject:
                case BackpressurePolicy::Throw:
                    metrics_.on_rejected();
                    return false;
                case BackpressurePolicy::DiscardOldest:
                    discarded = global_queue_.discard_oldest();
                    if (discarded) {
                        global_queue_size_.fetch_sub(1, std::memory_order_relaxed);
                    } else {
                        metrics_.on_rejected();
                        return false;
                    }
                    break;
                }
            }
        }

        in_flight_.fetch_add(1, std::memory_order_acq_rel);
        metrics_.on_submitted();
        global_queue_.push(std::move(node));
        const auto depth = global_queue_size_.fetch_add(1, std::memory_order_relaxed) + 1 +
                           local_queue_size_.load(std::memory_order_relaxed);
        if (config_.enable_latency_tracking) {
            metrics_.observe_queue_depth(depth);
        }
        maybe_scale_up_locked();
        should_notify = (waiting_workers_.load(std::memory_order_relaxed) > 0);
    }

    if (should_notify) {
        work_cv_.notify_one();
    }

    if (discarded) {
        abort_node(std::move(discarded), TaskStatus::Cancelled);
    }
    // `to_join` destructors join already-exiting retired threads outside queue_mutex_.
    (void)to_join;
    return true;
}

void ThreadPool::abort_node(std::unique_ptr<detail::TaskNode> node, TaskStatus reason) noexcept {
    if (!node) {
        return;
    }
    if (reason == TaskStatus::Expired) {
        metrics_.on_expired();
    } else {
        metrics_.on_cancelled();
    }
    if (node->abort) {
        try {
            node->abort(reason);
        } catch (...) {
        }
    } else if (node->control) {
        node->control->mark_finished(reason);
    }
    finish_in_flight();
}

void ThreadPool::finish_in_flight() noexcept {
    if (in_flight_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        std::lock_guard lock(done_mutex_);
        all_done_cv_.notify_all();
    }
}

void ThreadPool::execute_node(std::unique_ptr<detail::TaskNode> node, std::size_t /*worker_index*/) {
    if (!node) {
        return;
    }

    if (cancel_queued_on_stop_.load(std::memory_order_acquire)) {
        abort_node(std::move(node), TaskStatus::Cancelled);
        return;
    }

    const bool need_time = config_.enable_latency_tracking || node->has_deadline;
    const auto now = need_time ? Clock::now() : TimePoint{};
    if (node->control) {
        if (node->control->is_cancelled()) {
            abort_node(std::move(node), TaskStatus::Cancelled);
            return;
        }
        if (node->has_deadline && now >= node->deadline) {
            node->control->try_mark_expired();
            abort_node(std::move(node), TaskStatus::Expired);
            return;
        }
        if (!node->control->try_mark_running()) {
            // Raced with cancel() right before starting execution.
            abort_node(std::move(node), TaskStatus::Cancelled);
            return;
        }
    } else if (node->has_deadline && now >= node->deadline) {
        metrics_.on_expired();
        finish_in_flight();
        return;
    }

    metrics_.on_worker_active();
    const auto wait_ns = config_.enable_latency_tracking ? to_ns(now - node->enqueue_time) : 0;
    TaskStatus result = TaskStatus::Completed;

    if (node->invoke) {
        result = node->invoke();
    }

    const auto exec_ns = config_.enable_latency_tracking ? to_ns(Clock::now() - now) : 0;
    metrics_.on_worker_idle();

    switch (result) {
    case TaskStatus::Completed:
        metrics_.on_completed(wait_ns, exec_ns);
        break;
    case TaskStatus::Cancelled:
        metrics_.on_cancelled();
        break;
    default:
        metrics_.on_failed(wait_ns, exec_ns);
        break;
    }

    finish_in_flight();
}

std::uint64_t xorshift64(std::uint64_t& state) noexcept {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

std::unique_ptr<detail::TaskNode> ThreadPool::steal_from_others(std::size_t self_index,
                                                                std::uint64_t& rng_state) {
    const std::size_t n = slots_.size();
    if (n <= 1) {
        return nullptr;
    }
    const std::size_t start = static_cast<std::size_t>(xorshift64(rng_state) % n);

    for (std::size_t offset = 0; offset < n; ++offset) {
        const std::size_t victim = (start + offset) % n;
        if (victim == self_index) {
            continue;
        }
        auto& deque = slots_[victim]->deque;
        if (deque.empty()) {
            continue;
        }
        metrics_.on_steal_attempt();
        if (detail::TaskNode* raw = deque.steal()) {
            local_queue_size_.fetch_sub(1, std::memory_order_relaxed);
            metrics_.on_steal_success();
            return std::unique_ptr<detail::TaskNode>(raw);
        }
    }
    return nullptr;
}

std::unique_ptr<detail::TaskNode> ThreadPool::fetch_task_work_stealing(std::size_t self_index,
                                                                       std::uint64_t& rng_state) {
    // 1. Pop from own LIFO deque (hot cache, zero lock contention).
    if (detail::TaskNode* local = slots_[self_index]->deque.pop()) {
        local_queue_size_.fetch_sub(1, std::memory_order_relaxed);
        return std::unique_ptr<detail::TaskNode>(local);
    }

    // 2. Pull a small batch from global injection queue to amortize mutex overhead.
    if (global_queue_size_.load(std::memory_order_relaxed) > 0) {
        std::unique_ptr<detail::TaskNode> first;
        bool notify_producer = false;
        std::size_t pushed_local = 0;
        {
            std::lock_guard lock(queue_mutex_);
            if (!global_queue_.empty()) {
                first = global_queue_.pop();
                global_queue_size_.fetch_sub(1, std::memory_order_relaxed);

                const std::size_t qlen = global_queue_.size();
                const std::size_t nw = std::max<std::size_t>(1, live_workers_.load(std::memory_order_relaxed));
                const std::size_t batch = std::min<std::size_t>(8, qlen / nw + (qlen > 1 ? 1 : 0));
                for (std::size_t b = 0; b < batch && !global_queue_.empty(); ++b) {
                    auto extra = global_queue_.pop();
                    global_queue_size_.fetch_sub(1, std::memory_order_relaxed);
                    slots_[self_index]->deque.push(extra.release());
                    ++pushed_local;
                }
                notify_producer = (config_.max_queue_size > 0);
            }
        }
        if (pushed_local > 0) {
            local_queue_size_.fetch_add(pushed_local, std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            if (waiting_workers_.load(std::memory_order_relaxed) > 0) {
                work_cv_.notify_one();
            }
        }
        if (notify_producer) {
            not_full_cv_.notify_all();
        }
        if (first) {
            return first;
        }
    }

    // 3. Steal from another worker's deque.
    return steal_from_others(self_index, rng_state);
}

bool ThreadPool::any_local_deque_non_empty() const noexcept {
    if (local_queue_size_.load(std::memory_order_acquire) == 0) {
        return false;
    }
    for (const auto& slot : slots_) {
        if (!slot->deque.empty()) {
            return true;
        }
    }
    return false;
}

std::size_t ThreadPool::total_local_deque_size() const noexcept {
    std::size_t sum = 0;
    for (const auto& slot : slots_) {
        sum += slot->deque.approx_size();
    }
    return sum;
}

void ThreadPool::worker_loop(std::size_t slot_index) {
    tls_current_pool = this;
    tls_worker_index = slot_index;
    metrics_.on_worker_started();

    std::uint64_t rng_state = 0x9e3779b97f4a7c15ULL ^ (static_cast<std::uint64_t>(slot_index) + 1) * 0xbf58476d1ce4e5b9ULL;

    const bool is_ws = (config_.policy == SchedulingPolicy::WorkStealing);

    auto cleanup = [this, slot_index, is_ws]() {
        // Drain any remaining local tasks into the global queue before exiting.
        if (is_ws) {
            std::vector<std::unique_ptr<detail::TaskNode>> leftovers;
            while (detail::TaskNode* raw = slots_[slot_index]->deque.pop()) {
                local_queue_size_.fetch_sub(1, std::memory_order_relaxed);
                leftovers.emplace_back(raw);
            }
            if (!leftovers.empty()) {
                std::lock_guard lock(queue_mutex_);
                for (auto& node : leftovers) {
                    global_queue_.push(std::move(node));
                    global_queue_size_.fetch_add(1, std::memory_order_relaxed);
                }
                work_cv_.notify_all();
            }
        }
        slots_[slot_index]->active.store(false, std::memory_order_release);
        metrics_.on_worker_stopped();
        tls_current_pool = nullptr;
        tls_worker_index = std::numeric_limits<std::size_t>::max();
    };

    bool retired_self = false;

    while (true) {
        if (cancel_queued_on_stop_.load(std::memory_order_acquire)) {
            break;
        }

        if (is_ws) {
            if (auto task = fetch_task_work_stealing(slot_index, rng_state)) {
                execute_node(std::move(task), slot_index);
                continue;
            }
        }

        std::unique_ptr<detail::TaskNode> task;
        bool notify_producer = false;

        {
            std::unique_lock lock(queue_mutex_);

            if (!is_ws && !global_queue_.empty()) {
                task = global_queue_.pop();
                global_queue_size_.fetch_sub(1, std::memory_order_relaxed);
                notify_producer = (config_.max_queue_size > 0);
            } else {
                const bool has_work = [this, is_ws]() {
                    return !global_queue_.empty() || (is_ws && any_local_deque_non_empty());
                }();

                if (!has_work) {
                    if (stop_requested_.load(std::memory_order_acquire)) {
                        break;
                    }

                    waiting_workers_.fetch_add(1, std::memory_order_seq_cst);
                    std::atomic_thread_fence(std::memory_order_seq_cst);

                    auto predicate = [this, is_ws]() {
                        return stop_requested_.load(std::memory_order_acquire) ||
                               cancel_queued_on_stop_.load(std::memory_order_acquire) ||
                               !global_queue_.empty() || (is_ws && any_local_deque_non_empty());
                    };

                    if (live_workers_.load(std::memory_order_acquire) >
                        min_workers_.load(std::memory_order_acquire)) {
                        const bool woke =
                            work_cv_.wait_for(lock, config_.idle_timeout, predicate);
                        waiting_workers_.fetch_sub(1, std::memory_order_seq_cst);

                        if (!woke && !stop_requested_.load(std::memory_order_acquire) &&
                            global_queue_.empty() && (!is_ws || !any_local_deque_non_empty())) {
                            // Try retiring this idle worker without dropping below min_workers_.
                            std::size_t cur = live_workers_.load(std::memory_order_acquire);
                            while (cur > min_workers_.load(std::memory_order_acquire)) {
                                if (live_workers_.compare_exchange_weak(
                                        cur, cur - 1, std::memory_order_acq_rel,
                                        std::memory_order_acquire)) {
                                    retired_self = true;
                                    break;
                                }
                            }
                            if (retired_self) {
                                break;
                            }
                        }
                    } else {
                        work_cv_.wait(lock, predicate);
                        waiting_workers_.fetch_sub(1, std::memory_order_seq_cst);
                    }
                }

                if (cancel_queued_on_stop_.load(std::memory_order_acquire)) {
                    break;
                }
                if (!global_queue_.empty()) {
                    task = global_queue_.pop();
                    global_queue_size_.fetch_sub(1, std::memory_order_relaxed);
                    notify_producer = (config_.max_queue_size > 0);
                } else if (stop_requested_.load(std::memory_order_acquire) &&
                           (!is_ws || !any_local_deque_non_empty())) {
                    break;
                }
            }
        }

        if (notify_producer) {
            not_full_cv_.notify_one();
        }
        if (task) {
            execute_node(std::move(task), slot_index);
        }
    }

    cleanup();

    if (retired_self) {
        std::lock_guard lock(queue_mutex_);
        slots_[slot_index]->retired.store(true, std::memory_order_release);
        retired_slot_indices_.push_back(slot_index);
    } else {
        live_workers_.fetch_sub(1, std::memory_order_release);
    }
}

bool ThreadPool::try_help_one() {
    std::unique_ptr<detail::TaskNode> task;
    bool notify_producer = false;

    if (config_.policy == SchedulingPolicy::WorkStealing && is_current_worker()) {
        std::uint64_t rng_state = 0x9e3779b97f4a7c15ULL ^ (static_cast<std::uint64_t>(tls_worker_index) + 1);
        task = fetch_task_work_stealing(tls_worker_index, rng_state);
    } else {
        std::lock_guard lock(queue_mutex_);
        if (!global_queue_.empty()) {
            task = global_queue_.pop();
            global_queue_size_.fetch_sub(1, std::memory_order_relaxed);
            notify_producer = (config_.max_queue_size > 0);
        }
    }

    if (notify_producer) {
        not_full_cv_.notify_one();
    }
    if (task) {
        execute_node(std::move(task), tls_worker_index);
        return true;
    }
    return false;
}

void ThreadPool::wait_all() {
    if (is_current_worker()) {
        while (in_flight_.load(std::memory_order_acquire) != 0) {
            if (!try_help_one()) {
                std::this_thread::yield();
            }
        }
        return;
    }
    std::unique_lock lock(done_mutex_);
    all_done_cv_.wait(lock, [this]() { return in_flight_.load(std::memory_order_acquire) == 0; });
}

void ThreadPool::shutdown(ShutdownMode mode) {
    bool expected = false;
    if (!shutdown_started_.compare_exchange_strong(expected, true, std::memory_order_acq_rel,
                                                   std::memory_order_acquire)) {
        return;
    }

    std::vector<detail::JoinableThread> threads_to_join;
    {
        std::lock_guard lock(queue_mutex_);
        stop_requested_.store(true, std::memory_order_release);
        if (mode == ShutdownMode::CancelQueued) {
            cancel_queued_on_stop_.store(true, std::memory_order_release);
        }
        threads_to_join.reserve(slots_.size());
        for (auto& slot : slots_) {
            if (slot->thread.joinable()) {
                threads_to_join.push_back(std::move(slot->thread));
            }
        }
        retired_slot_indices_.clear();
    }

    work_cv_.notify_all();
    not_full_cv_.notify_all();

    // Join all workers outside queue_mutex_.
    for (auto& t : threads_to_join) {
        if (t.joinable()) {
            t.join();
        }
    }

    // Abort any remaining queued tasks (CancelQueued mode or defensive cleanup).
    std::vector<std::unique_ptr<detail::TaskNode>> leftovers;
    {
        std::lock_guard lock(queue_mutex_);
        while (!global_queue_.empty()) {
            leftovers.push_back(global_queue_.pop());
            global_queue_size_.fetch_sub(1, std::memory_order_relaxed);
        }
        if (config_.policy == SchedulingPolicy::WorkStealing) {
            for (auto& slot : slots_) {
                while (detail::TaskNode* raw = slot->deque.pop()) {
                    local_queue_size_.fetch_sub(1, std::memory_order_relaxed);
                    leftovers.emplace_back(raw);
                }
            }
        }
    }

    for (auto& node : leftovers) {
        abort_node(std::move(node), TaskStatus::Cancelled);
    }

    std::lock_guard done_lock(done_mutex_);
    all_done_cv_.notify_all();
}

void ThreadPool::resize(std::size_t new_min_workers, std::size_t new_max_workers) {
    if (new_min_workers == 0 || new_max_workers < new_min_workers) {
        throw std::invalid_argument("resize: require 1 <= new_min_workers <= new_max_workers");
    }
    if (new_max_workers > slots_.size()) {
        new_max_workers = slots_.size();
        if (new_min_workers > new_max_workers) {
            new_min_workers = new_max_workers;
        }
    }

    std::vector<detail::JoinableThread> to_join;
    {
        std::lock_guard lock(queue_mutex_);
        if (stop_requested_.load(std::memory_order_acquire)) {
            return;
        }
        min_workers_.store(new_min_workers, std::memory_order_release);
        max_workers_.store(new_max_workers, std::memory_order_release);

        if (!retired_slot_indices_.empty()) {
            for (std::size_t idx : retired_slot_indices_) {
                auto& slot = *slots_[idx];
                if (slot.retired.load(std::memory_order_acquire) && slot.thread.joinable()) {
                    to_join.push_back(std::move(slot.thread));
                    slot.retired.store(false, std::memory_order_relaxed);
                }
            }
            retired_slot_indices_.clear();
        }

        // Spawn up to new_min_workers immediately.
        for (std::size_t i = 0;
             i < new_max_workers && live_workers_.load(std::memory_order_acquire) < new_min_workers;
             ++i) {
            if (!slots_[i]->active.load(std::memory_order_acquire) &&
                !slots_[i]->retired.load(std::memory_order_acquire) &&
                !slots_[i]->thread.joinable()) {
                spawn_worker_locked(i);
            }
        }
    }

    work_cv_.notify_all();
    (void)to_join;
}

std::size_t ThreadPool::worker_count() const noexcept {
    return live_workers_.load(std::memory_order_acquire);
}

std::size_t ThreadPool::queue_depth() const noexcept {
    return global_queue_size_.load(std::memory_order_relaxed) +
           local_queue_size_.load(std::memory_order_relaxed);
}

MetricsSnapshot ThreadPool::metrics() const {
    return metrics_.snapshot(queue_depth());
}

} // namespace threadforge
