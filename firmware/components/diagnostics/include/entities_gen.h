// SPDX-License-Identifier: MPL-2.0
// Generated from shared/entities.yaml by tools/generate_entities.py. Do not edit.
#pragma once

// X(id, key, name, is_text, unit, device_class, state_class, main, off_by_default)
#define ENTITY_LIST(X) \
    X(health, "health", "Health", 1, "", "", "", 1, 0) \
    X(health_reason, "health_reason", "Health reason", 1, "", "", "", 1, 0) \
    X(lost_messages, "lost_messages", "Lost Thread messages", 0, "%", "", "measurement", 1, 0) \
    X(interrupted_by_wifi, "interrupted_by_wifi", "Interrupted by own Wi-Fi", 0, "%", "", "measurement", 1, 0) \
    X(channel_busy, "channel_busy", "Thread channel busy", 0, "%", "", "measurement", 0, 0) \
    X(retries, "retries", "Repeated transmissions", 0, "%", "", "measurement", 0, 0) \
    X(damaged_frames, "damaged_frames", "Damaged packets received", 0, "%", "", "measurement", 0, 0) \
    X(thread_role, "thread_role", "Thread role", 1, "", "", "", 0, 0) \
    X(thread_channel, "thread_channel", "Thread channel", 0, "", "", "", 0, 0) \
    X(thread_network_name, "thread_network_name", "Thread network name", 1, "", "", "", 0, 0) \
    X(thread_devices, "thread_devices", "Thread devices", 0, "", "", "measurement", 1, 0) \
    X(thread_neighbors, "thread_neighbors", "Direct Thread neighbours", 0, "", "", "measurement", 0, 0) \
    X(thread_children, "thread_children", "Thread child devices", 0, "", "", "measurement", 0, 0) \
    X(thread_routers, "thread_routers", "Thread routers", 0, "", "", "measurement", 0, 0) \
    X(other_border_routers, "other_border_routers", "Other border routers", 0, "", "", "measurement", 0, 0) \
    X(thread_rx_packets, "thread_rx_packets", "Thread packets received", 0, "", "", "total_increasing", 0, 0) \
    X(thread_tx_packets, "thread_tx_packets", "Thread packets sent", 0, "", "", "total_increasing", 0, 0) \
    X(routed_in_packets, "routed_in_packets", "Packets into Thread", 0, "", "", "total_increasing", 0, 0) \
    X(routed_out_packets, "routed_out_packets", "Packets out of Thread", 0, "", "", "total_increasing", 0, 0) \
    X(wifi_signal, "wifi_signal", "Wi-Fi signal", 0, "dBm", "signal_strength", "measurement", 0, 0) \
    X(wifi_channel, "wifi_channel", "Wi-Fi channel", 0, "", "", "", 0, 0) \
    X(wifi_reconnects, "wifi_reconnects", "Wi-Fi reconnects", 0, "", "", "total_increasing", 0, 0) \
    X(uptime, "uptime", "Running time", 0, "s", "duration", "total_increasing", 0, 0) \
    X(free_memory, "free_memory", "Free memory", 0, "B", "data_size", "measurement", 0, 0) \
    X(lowest_free_memory, "lowest_free_memory", "Lowest free memory", 0, "B", "data_size", "measurement", 0, 0) \
    X(temperature, "temperature", "Chip temperature", 0, "°C", "temperature", "measurement", 0, 0) \
    X(restart_reason, "restart_reason", "Last restart reason", 1, "", "", "", 0, 0) \
    X(radio_mode, "radio_mode", "Radio mode", 1, "", "", "", 0, 0) \
    X(radio_priority, "radio_priority", "Radio priority now", 1, "", "", "", 0, 0)
