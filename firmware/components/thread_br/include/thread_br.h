// SPDX-License-Identifier: MPL-2.0
// Everything that talks to OpenThread. Other components only use these calls;
// each of them takes the OpenThread lock itself.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_netif.h"

#define TBR_TLVS_MAX 254
#define TBR_NEIGHBORS_MAX 32
#define TBR_HOSTS_MAX 24
#define TBR_ROUTERS_MAX 16
#define TBR_CHILDREN_MAX 16
#define TBR_ROUTER_IDS 63

typedef enum {
    TBR_ROLE_DISABLED,
    TBR_ROLE_DETACHED,
    TBR_ROLE_CHILD,
    TBR_ROLE_ROUTER,
    TBR_ROLE_LEADER,
} tbr_role_t;

typedef struct {
    bool started;
    bool has_dataset;
    bool br_running;
    tbr_role_t role;
    uint8_t channel;
    char network_name[17];
    uint32_t partition_id;
    uint16_t rloc16;
    uint16_t pan_id;
    uint8_t ext_pan_id[8];
    uint8_t ext_address[8];
    uint8_t neighbors;
    uint8_t children;
    uint8_t routers;
    uint16_t other_border_routers;
} tbr_state_t;

// Totals since start, as OpenThread counts them.
typedef struct {
    uint32_t tx_total;
    uint32_t tx_ack_requested;
    uint32_t tx_retry;
    uint32_t tx_direct_expired;    // given up after all tries
    uint32_t tx_indirect_expired;  // same, for sleeping devices
    uint32_t tx_err_cca;           // channel access failed (busy or own Wi-Fi)
    uint32_t tx_err_abort;
    uint32_t rx_total;
    uint32_t rx_err_fcs;           // damaged frames
    uint32_t rx_err_other;
    uint32_t ip_tx;
    uint32_t ip_rx;
    uint32_t ip_tx_fail;
    uint32_t routed_in;
    uint32_t routed_out;
} tbr_counters_t;

typedef struct {
    uint8_t ext_address[8];
    uint16_t rloc16;
    int8_t rssi;
    int8_t rssi_last;
    uint8_t link_quality;
    bool is_child;
    bool mains_powered;       // listens all the time
    uint32_t age_s;           // since last heard
    uint16_t frame_error;     // 0..10000 (percent * 100)
    uint16_t message_error;   // 0..10000
    char name[64];            // registered host name, if known
} tbr_neighbor_t;

typedef struct {
    char name[64];
    char address[46];
} tbr_host_t;

typedef struct {
    uint16_t rloc16;
    uint8_t link_quality;
    bool mains_powered;
} tbr_map_child_t;

typedef struct {
    uint8_t ext_address[8];
    uint16_t rloc16;
    uint8_t router_id;
    bool is_self;
    bool is_leader;
    bool is_border_router;
    uint8_t link_quality[TBR_ROUTER_IDS];  // to the router with that id, 0..3
    uint8_t child_count;
    tbr_map_child_t children[TBR_CHILDREN_MAX];
} tbr_map_router_t;

typedef struct {
    bool running;
    bool complete;
    uint8_t count;
    tbr_map_router_t routers[TBR_ROUTERS_MAX];
} tbr_map_t;

typedef struct {
    uint16_t sent;
    uint16_t received;
    uint32_t avg_ms;
    uint16_t max_ms;
} tbr_ping_result_t;

// Dataset fields, used to convert between the OTBR JSON format and TLVs.
typedef struct {
    bool has_active_timestamp, has_pending_timestamp;
    uint64_t active_seconds, pending_seconds;
    uint16_t active_ticks, pending_ticks;
    bool active_authoritative, pending_authoritative;
    bool has_channel, has_channel_mask, has_ext_pan_id, has_mesh_local_prefix;
    bool has_network_key, has_network_name, has_pan_id, has_pskc, has_security_policy, has_delay;
    uint16_t channel;
    uint32_t channel_mask;
    uint8_t ext_pan_id[8];
    uint8_t mesh_local_prefix[8];
    uint8_t network_key[16];
    char network_name[17];
    uint16_t pan_id;
    uint8_t pskc[16];
    uint32_t delay_ms;
    uint16_t rotation_time;
    bool obtain_network_key, native_commissioning, routers, external_commissioning, commercial_commissioning,
        autonomous_enrollment, network_key_provisioning, toble_link, non_ccm_routers;
} tbr_dataset_t;

esp_err_t tbr_start(void);
// Starts border routing on the given network interface. Call once.
esp_err_t tbr_start_border_router(esp_netif_t *backbone, const char *name);

void tbr_get_state(tbr_state_t *out);
void tbr_get_counters(tbr_counters_t *out);
size_t tbr_get_neighbors(tbr_neighbor_t *out, size_t max);
size_t tbr_get_hosts(tbr_host_t *out, size_t max);
// Devices that registered a name with the router.
size_t tbr_count_hosts(void);

// pending selects the pending dataset. Returns ESP_ERR_NOT_FOUND if there is none.
esp_err_t tbr_get_dataset_tlvs(bool pending, uint8_t *tlvs, size_t *len);
// ESP_ERR_INVALID_STATE: the active dataset cannot change while Thread runs.
esp_err_t tbr_set_dataset_tlvs(bool pending, const uint8_t *tlvs, size_t len);
esp_err_t tbr_parse_dataset(const uint8_t *tlvs, size_t len, tbr_dataset_t *out);
// Builds TLVs. Fields missing in d are taken from base, or generated for a new network.
esp_err_t tbr_build_dataset(const tbr_dataset_t *d, const uint8_t *base, size_t base_len, uint8_t *out, size_t *len);
esp_err_t tbr_erase_dataset(bool pending);

esp_err_t tbr_create_network(uint8_t channel, const char *name);
esp_err_t tbr_set_enabled(bool enabled);
// Stops Thread and removes the network from this device.
esp_err_t tbr_leave(void);
esp_err_t tbr_change_channel(uint8_t channel, uint32_t delay_ms);

esp_err_t tbr_border_agent_id(uint8_t id[16]);
const char *tbr_version(void);

// Blocks for about two seconds. rssi[0] is channel 11. -128 means not measured.
esp_err_t tbr_energy_scan(int8_t rssi[16]);
// Pings a device by its short address inside the Thread network. Blocks.
esp_err_t tbr_ping_rloc16(uint16_t rloc16, uint16_t count, uint32_t interval_ms, tbr_ping_result_t *out);
// Asks all routers for their links. The result is read with tbr_get_map().
esp_err_t tbr_start_map(void);
void tbr_get_map(tbr_map_t *out);

// Extra tries for sleeping (battery) devices and the channel busy threshold.
void tbr_set_indirect_retries(uint8_t retries);
// Call every few seconds. Frees OpenThread when the radio dropped a channel measurement.
void tbr_release_stuck_scan(void);
