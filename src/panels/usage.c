#include "panels/rows.h"
#include "platform/launch.h"

#include <psapi.h>
#include <stdio.h>
#include <string.h>

// The panels that show how busy something is: cpu, memory, network and battery

constexpr float    GRAPH_HEIGHT        = 60;
constexpr float    BAR_HEIGHT          = 14;
constexpr float    GAP                 = 6;
constexpr uint32_t INTERVAL_MS         = 2000; // Unless a widget has already measured at another one
constexpr uint32_t BATTERY_INTERVAL_MS = 10000;
constexpr float    LEAST_RATE          = 10 * 1024; // A graph of less would make a few bytes look like a lot

constexpr int ACTION_MORE = 1;

static void add_graph(PanelView *view, const History *history, float top, char *label) {
    char     spoken[sizeof(((PanelItem *)nullptr)->label)];
    uint64_t seconds = (uint64_t)history->step_ms * HISTORY_CAP / 1000;
    bool     minutes = seconds >= 120;
    snprintf(spoken, sizeof(spoken), "%s of the last %llu %s", label, minutes ? seconds / 60 : seconds,
             minutes ? "minutes" : "seconds");
    PanelItem item = rows_item(view, GRAPH_HEIGHT);
    item.role      = PANEL_GRAPH;
    item.graph     = history;
    item.level     = top;
    panel_label(&item, s(spoken));
    panel_add(view, item, S(""));
    view->height += GAP;
}

static double gigabytes(uint64_t bytes) {
    return (double)bytes / (1024.0 * 1024 * 1024);
}

// Goes on with what a widget has measured
static void open_usage(Panel *panel, const PanelHost *host) {
    if (host->history != nullptr) {
        memcpy(panel->state.usage.history, host->history, sizeof(panel->state.usage.history));
    }
    History *first     = &panel->state.usage.history[0];
    panel->interval_ms = first->count > 0 ? first->step_ms : INTERVAL_MS;
    for (size_t i = 0; i < HISTORY_SERIES; i++) {
        panel->state.usage.history[i].step_ms = panel->interval_ms;
    }
}

static void record(Panel *panel, size_t series, float value) {
    history_add(&panel->state.usage.history[series], panel->interval_ms, GetTickCount64(), value);
}

static float latest(const History *history) {
    return history_at(history, history->count - 1);
}

// Processor

static bool open_cpu(Panel *panel, const PanelHost *host) {
    unsigned unused = 0;
    open_usage(panel, host);
    return cpu_measure(&panel->state.usage.meter.cpu, &unused); // The next one measures from here
}

static void tick_cpu(Panel *panel) {
    unsigned percent = 0;
    if (cpu_measure(&panel->state.usage.meter.cpu, &percent)) {
        record(panel, 0, (float)percent);
    }
}

static void build_cpu(Panel *panel, PanelView *view) {
    const History          *history = &panel->state.usage.history[0];
    PERFORMANCE_INFORMATION info    = { .cb = sizeof(info) };
    uint64_t                minutes = GetTickCount64() / 60000;
    rows_begin(view);
    if (history->count > 0) {
        rows_add(view, "Processor", "%.0f%%", (double)latest(history));
    } else {
        rows_add(view, "Processor", "measuring");
    }
    add_graph(view, history, 100, "Processor use");
    if (GetPerformanceInfo(&info, sizeof(info))) {
        rows_add(view, "Processes", "%lu", info.ProcessCount);
        rows_add(view, "Threads", "%lu", info.ThreadCount);
    }
    rows_add(view, "Up time", "%llu d %llu h %llu min", minutes / 1440, minutes / 60 % 24, minutes % 60);
    rows_button(view, S("tasks"), S("Task Manager"), ACTION_MORE);
}

static bool click_task_manager(Panel *, int action, float) {
    return action != ACTION_MORE || !launch(S("taskmgr.exe"), S(""));
}

// Memory

static void tick_memory(Panel *panel) {
    MEMORYSTATUSEX status = { .dwLength = sizeof(status) };
    if (GlobalMemoryStatusEx(&status)) {
        record(panel, 0, (float)status.dwMemoryLoad);
    }
}

static bool open_memory(Panel *panel, const PanelHost *host) {
    open_usage(panel, host);
    tick_memory(panel);
    return true;
}

static void build_memory(Panel *panel, PanelView *view) {
    MEMORYSTATUSEX          status = { .dwLength = sizeof(status) };
    PERFORMANCE_INFORMATION info   = { .cb = sizeof(info) };
    rows_begin(view);
    if (GlobalMemoryStatusEx(&status) && GetPerformanceInfo(&info, sizeof(info))) {
        rows_add(view, "Memory", "%lu%%", status.dwMemoryLoad);
        add_graph(view, &panel->state.usage.history[0], 100, "Memory use");
        rows_add(view, "In use", "%.1f of %.1f GB", gigabytes(status.ullTotalPhys - status.ullAvailPhys),
                 gigabytes(status.ullTotalPhys));
        rows_add(view, "Available", "%.1f GB", gigabytes(status.ullAvailPhys));
        rows_add(view, "Committed", "%.1f of %.1f GB", gigabytes((uint64_t)info.CommitTotal * info.PageSize),
                 gigabytes((uint64_t)info.CommitLimit * info.PageSize));
    }
    rows_button(view, S("tasks"), S("Task Manager"), ACTION_MORE);
}

// Network

static bool open_network(Panel *panel, const PanelHost *host) {
    open_usage(panel, host);
    network_measure(&panel->state.usage.meter.network, GetTickCount64());
    return true;
}

static void tick_network(Panel *panel) {
    NetworkMeter *meter = &panel->state.usage.meter.network;
    bool          first = meter->last_ms == 0; // Just connected
    if (network_measure(meter, GetTickCount64()) && !first) {
        record(panel, 0, (float)meter->down);
        record(panel, 1, (float)meter->up);
    }
}

static void add_rate(PanelView *view, const History *history, float top, char *name) {
    char text[32] = "measuring";
    if (history->count > 0) {
        rate_text((double)latest(history), text, sizeof(text));
    }
    rows_add(view, name, "%s", text);
    add_graph(view, history, top, name);
}

static void build_network(Panel *panel, PanelView *view) {
    const NetworkState *state = &panel->state.usage.meter.network.last;
    const History      *down = &panel->state.usage.history[0], *up = &panel->state.usage.history[1];
    rows_begin(view);
    if (panel->state.usage.meter.network.last_ms == 0) {
        rows_add(view, "Network", "offline");
    } else {
        float top = history_highest(down) > history_highest(up) ? history_highest(down) : history_highest(up);
        top       = top > LEAST_RATE ? top : LEAST_RATE; // The same for both, so they can be compared
        rows_add(view, "Network", "%s", state->name);
        if (state->limited) {
            rows_add(view, "Internet", "not reachable");
        }
        add_rate(view, down, top, "Download");
        add_rate(view, up, top, "Upload");
        rows_add(view, "Received", "%.2f GB", gigabytes(state->received));
        rows_add(view, "Sent", "%.2f GB", gigabytes(state->sent));
    }
    rows_button(view, S("settings"), S("Network settings"), ACTION_MORE);
}

static bool click_network(Panel *, int action, float) {
    return action != ACTION_MORE || !launch(S("ms-settings:network"), S(""));
}

// Battery

static bool open_battery(Panel *panel, const PanelHost *) {
    panel->interval_ms = BATTERY_INTERVAL_MS;
    return true;
}

static void build_battery(Panel *, PanelView *view) {
    SYSTEM_POWER_STATUS status;
    rows_begin(view);
    if (!GetSystemPowerStatus(&status) || !battery_present(&status)) {
        rows_add(view, "Battery", "none");
    } else {
        rows_add(view, "Battery", "%u%%", status.BatteryLifePercent);
        PanelItem charge = rows_item(view, BAR_HEIGHT);
        charge.role      = PANEL_PROGRESS;
        charge.level     = (float)status.BatteryLifePercent / 100;
        panel_label(&charge, S("Charge"));
        panel_add(view, charge, S(""));
        view->height += GAP;
        rows_add(view, "State", "%s", battery_state(&status));
        if (status.BatteryLifeTime != (DWORD)-1) {
            rows_add(view, "Time left", "%lu h %lu min", status.BatteryLifeTime / 3600,
                     status.BatteryLifeTime / 60 % 60);
        }
    }
    rows_button(view, S("settings"), S("Power settings"), ACTION_MORE);
}

static bool click_battery(Panel *, int action, float) {
    return action != ACTION_MORE || !launch(S("ms-settings:powersleep"), S(""));
}

const PanelType PANEL_CPU = {
    .name = "cpu", .open = open_cpu, .build = build_cpu, .click = click_task_manager, .tick = tick_cpu
};
const PanelType PANEL_MEMORY = {
    .name = "memory", .open = open_memory, .build = build_memory, .click = click_task_manager, .tick = tick_memory
};
const PanelType PANEL_NETWORK = {
    .name = "network", .open = open_network, .build = build_network, .click = click_network, .tick = tick_network
};
const PanelType PANEL_BATTERY = {
    .name = "battery", .open = open_battery, .build = build_battery, .click = click_battery
};
