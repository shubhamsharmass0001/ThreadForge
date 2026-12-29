#include "threadforge/types.hpp"

#include <iomanip>
#include <sstream>

namespace threadforge {

const char* to_string(SchedulingPolicy policy) noexcept {
    switch (policy) {
    case SchedulingPolicy::Fifo:
        return "FIFO";
    case SchedulingPolicy::Lifo:
        return "LIFO";
    case SchedulingPolicy::Priority:
        return "Priority";
    case SchedulingPolicy::WorkStealing:
        return "WorkStealing";
    }
    return "Unknown";
}

const char* to_string(TaskStatus status) noexcept {
    switch (status) {
    case TaskStatus::Pending:
        return "Pending";
    case TaskStatus::Running:
        return "Running";
    case TaskStatus::Completed:
        return "Completed";
    case TaskStatus::Failed:
        return "Failed";
    case TaskStatus::Cancelled:
        return "Cancelled";
    case TaskStatus::Expired:
        return "Expired";
    case TaskStatus::Rejected:
        return "Rejected";
    }
    return "Unknown";
}

const char* to_string(WaitResult result) noexcept {
    switch (result) {
    case WaitResult::Ready:
        return "Ready";
    case WaitResult::Timeout:
        return "Timeout";
    case WaitResult::Cancelled:
        return "Cancelled";
    case WaitResult::Expired:
        return "Expired";
    case WaitResult::PoolStopped:
        return "PoolStopped";
    }
    return "Unknown";
}

std::string MetricsSnapshot::to_json() const {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "{\n"
        << "  \"total_submitted\": " << total_submitted << ",\n"
        << "  \"completed_tasks\": " << completed_tasks << ",\n"
        << "  \"failed_tasks\": " << failed_tasks << ",\n"
        << "  \"cancelled_tasks\": " << cancelled_tasks << ",\n"
        << "  \"expired_tasks\": " << expired_tasks << ",\n"
        << "  \"rejected_tasks\": " << rejected_tasks << ",\n"
        << "  \"active_workers\": " << active_workers << ",\n"
        << "  \"idle_workers\": " << idle_workers << ",\n"
        << "  \"current_workers\": " << current_workers << ",\n"
        << "  \"peak_workers\": " << peak_workers << ",\n"
        << "  \"queue_depth\": " << queue_depth << ",\n"
        << "  \"peak_queue_depth\": " << peak_queue_depth << ",\n"
        << "  \"avg_wait_time_ns\": " << avg_wait_time_ns << ",\n"
        << "  \"avg_exec_time_ns\": " << avg_exec_time_ns << ",\n"
        << "  \"p50_exec_time_ns\": " << p50_exec_time_ns << ",\n"
        << "  \"p95_exec_time_ns\": " << p95_exec_time_ns << ",\n"
        << "  \"p99_exec_time_ns\": " << p99_exec_time_ns << ",\n"
        << "  \"throughput_tasks_per_sec\": " << throughput_tasks_per_sec << ",\n"
        << "  \"steal_attempts\": " << steal_attempts << ",\n"
        << "  \"steal_successes\": " << steal_successes << ",\n"
        << "  \"elapsed_seconds\": " << elapsed_seconds << "\n"
        << "}";
    return oss.str();
}

} // namespace threadforge
