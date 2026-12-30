#include "reach/support/workload.h"

#include "reach/support/motion.h"

#include <array>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <new>
#include <string>

struct reach_workload_session_state
{
    std::string application;
    std::string report_path;
    std::string snapshots_path;
    double started_seconds = 0.0;
};

struct reach_workload_metrics_slot
{
    reach_workload_metrics_fn provider = nullptr;
    void *user = nullptr;
};

static constexpr size_t REACH_WORKLOAD_MAX_PROVIDERS = 8;
static constexpr size_t REACH_WORKLOAD_MAX_METRICS = 64;

static std::atomic<bool> workload_enabled{false};
static std::array<std::atomic<uint64_t>, REACH_WORKLOAD_COUNTER_COUNT> workload_counters{};
static std::atomic<uint64_t> retained_bytes{0};
static std::atomic<uint64_t> peak_retained_bytes{0};
static std::mutex workload_mutex;
static reach_workload_session_state *active_session = nullptr;
static std::array<reach_workload_metrics_slot, REACH_WORKLOAD_MAX_PROVIDERS> metrics_slots{};

static const char *const counter_names[] = {"wakeups",
                                            "app_updates",
                                            "capsule_ticks",
                                            "scalar_advances",
                                            "loader_advances",
                                            "layouts",
                                            "command_builds",
                                            "render_executions",
                                            "raster_passes",
                                            "swap_chain_presents",
                                            "dcomp_commits",
                                            "property_submissions",
                                            "native_placement_requests",
                                            "dwm_updates",
                                            "thumbnail_registrations",
                                            "thumbnail_releases",
                                            "wuc_executions",
                                            "dcomp_executions",
                                            "fallback_executions",
                                            "visual_tree_mutations",
                                            "scene_transform_submissions"};

static_assert(sizeof(counter_names) / sizeof(counter_names[0]) == REACH_WORKLOAD_COUNTER_COUNT);

int32_t reach_workload_enabled(void)
{
    return workload_enabled.load(std::memory_order_relaxed) ? 1 : 0;
}

void reach_workload_add(reach_workload_counter counter, uint64_t amount)
{
    if (reach_workload_enabled() && counter >= 0 && counter < REACH_WORKLOAD_COUNTER_COUNT)
        workload_counters[counter].fetch_add(amount, std::memory_order_relaxed);
}

void reach_workload_adjust_retained_bytes(int64_t difference)
{
    if (!reach_workload_enabled())
        return;
    uint64_t current =
        difference >= 0
            ? retained_bytes.fetch_add((uint64_t)difference, std::memory_order_relaxed) + difference
            : retained_bytes.fetch_sub((uint64_t)-difference, std::memory_order_relaxed) +
                  difference;
    uint64_t peak = peak_retained_bytes.load(std::memory_order_relaxed);
    while (current > peak &&
           !peak_retained_bytes.compare_exchange_weak(peak, current, std::memory_order_relaxed))
    {
    }
}

void reach_workload_read(reach_workload_snapshot *out)
{
    if (out == nullptr)
        return;
    for (size_t index = 0; index < REACH_WORKLOAD_COUNTER_COUNT; ++index)
        out->counters[index] = workload_counters[index].load(std::memory_order_relaxed);
    out->retained_surface_bytes = retained_bytes.load(std::memory_order_relaxed);
    out->peak_retained_surface_bytes = peak_retained_bytes.load(std::memory_order_relaxed);
}

void reach_workload_register_metrics(reach_workload_metrics_fn provider, void *user)
{
    if (provider == nullptr)
        return;
    std::lock_guard<std::mutex> lock(workload_mutex);
    for (reach_workload_metrics_slot &slot : metrics_slots)
    {
        if (slot.provider == provider && slot.user == user)
            return;
    }
    for (reach_workload_metrics_slot &slot : metrics_slots)
    {
        if (slot.provider == nullptr)
        {
            slot.provider = provider;
            slot.user = user;
            return;
        }
    }
}

void reach_workload_unregister_metrics(reach_workload_metrics_fn provider, void *user)
{
    if (provider == nullptr)
        return;
    std::lock_guard<std::mutex> lock(workload_mutex);
    for (reach_workload_metrics_slot &slot : metrics_slots)
    {
        if (slot.provider == provider && slot.user == user)
        {
            slot.provider = nullptr;
            slot.user = nullptr;
            return;
        }
    }
}

static void reach_workload_write_phase_locked(const reach_workload_session_state *session,
                                              const char *phase)
{
    if (session == nullptr || phase == nullptr || *phase == '\0')
        return;
    try
    {
        reach_workload_snapshot snapshot = {};
        reach_workload_read(&snapshot);
        reach_workload_metric metrics[REACH_WORKLOAD_MAX_METRICS] = {};
        size_t metric_count = 0;
        for (const reach_workload_metrics_slot &slot : metrics_slots)
        {
            if (slot.provider == nullptr || metric_count >= REACH_WORKLOAD_MAX_METRICS)
                continue;
            size_t added = slot.provider(slot.user, &metrics[metric_count],
                                         REACH_WORKLOAD_MAX_METRICS - metric_count);
            if (added > REACH_WORKLOAD_MAX_METRICS - metric_count)
                added = REACH_WORKLOAD_MAX_METRICS - metric_count;
            metric_count += added;
        }

        std::ofstream out(std::filesystem::u8path(session->snapshots_path), std::ios::app);
        out << "{\"schema\":2,\"application\":\"" << session->application << "\",\"phase\":\""
            << phase
            << "\",\"elapsed_seconds\":" << (reach_motion_now_seconds() - session->started_seconds)
            << ",\"counters\":{";
        for (size_t index = 0; index < REACH_WORKLOAD_COUNTER_COUNT; ++index)
        {
            out << "\"" << counter_names[index] << "\":" << snapshot.counters[index]
                << (index + 1 < REACH_WORKLOAD_COUNTER_COUNT ? "," : "");
        }
        out << "},\"retained_surface_bytes\":" << snapshot.retained_surface_bytes
            << ",\"peak_retained_surface_bytes\":" << snapshot.peak_retained_surface_bytes
            << ",\"metrics\":{";
        size_t written = 0;
        for (size_t index = 0; index < metric_count; ++index)
        {
            if (metrics[index].name == nullptr || *metrics[index].name == '\0')
                continue;
            out << (written > 0 ? "," : "") << "\"" << metrics[index].name
                << "\":" << metrics[index].value;
            ++written;
        }
        out << "}}\n";
        out.flush();
    }
    catch (...)
    {
    }
}

void reach_workload_record_phase(const char *phase)
{
    if (!reach_workload_enabled() || phase == nullptr || *phase == '\0')
        return;
    std::lock_guard<std::mutex> lock(workload_mutex);
    reach_workload_write_phase_locked(active_session, phase);
}

reach_workload_session::reach_workload_session(const char *application)
{
    const char *prefix = std::getenv("REACH_WORKLOAD_REPORT");
    if (prefix == nullptr || *prefix == '\0' || application == nullptr)
        return;
    state = new (std::nothrow) reach_workload_session_state();
    if (state == nullptr)
        return;
    state->application = application;
    state->report_path = std::string(prefix) + "." + application + ".json";
    state->snapshots_path = std::string(prefix) + "." + application + ".snapshots.jsonl";
    state->started_seconds = reach_motion_now_seconds();
    {
        std::lock_guard<std::mutex> lock(workload_mutex);
        active_session = state;
    }
    workload_enabled.store(true, std::memory_order_relaxed);
}

reach_workload_session::~reach_workload_session()
{
    if (state == nullptr)
        return;
    {
        std::lock_guard<std::mutex> lock(workload_mutex);
        reach_workload_write_phase_locked(state, "shutdown");
        if (active_session == state)
            active_session = nullptr;
    }
    workload_enabled.store(false, std::memory_order_relaxed);
    try
    {
        reach_workload_snapshot snapshot = {};
        reach_workload_read(&snapshot);
        std::ofstream report(std::filesystem::u8path(state->report_path));
        report << "{\n  \"schema\": 1,\n  \"elapsed_seconds\": "
               << reach_motion_now_seconds() - state->started_seconds << ",\n  \"counters\": {\n";
        for (size_t index = 0; index < REACH_WORKLOAD_COUNTER_COUNT; ++index)
            report << "    \"" << counter_names[index] << "\": " << snapshot.counters[index]
                   << (index + 1 < REACH_WORKLOAD_COUNTER_COUNT ? ",\n" : "\n");
        report << "  },\n  \"retained_surface_bytes\": " << snapshot.retained_surface_bytes
               << ",\n  \"peak_retained_surface_bytes\": " << snapshot.peak_retained_surface_bytes
               << "\n}\n";
    }
    catch (...)
    {
    }
    delete state;
    state = nullptr;
}
