// SPDX-License-Identifier: MPL-2.0
#include "thread_br.h"

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_coex_i154.h"
#include "esp_coexist.h"
#include "esp_ieee802154.h"
#include "esp_log.h"
#include "esp_openthread.h"
#include "esp_openthread_border_router.h"
#include "esp_openthread_lock.h"
#include "esp_openthread_netif_glue.h"
#include "esp_openthread_types.h"
#include "openthread/border_agent.h"
#include "openthread/border_routing.h"
#include "openthread/dataset.h"
#include "openthread/dataset_ftd.h"
#include "openthread/instance.h"
#include "openthread/ip6.h"
#include "openthread/link.h"
#include "openthread/mesh_diag.h"
#include "openthread/ping_sender.h"
#include "openthread/platform/radio.h"
#include "openthread/srp_server.h"
#include "openthread/thread.h"
#include "openthread/thread_ftd.h"
#include "events.h"

static const char *TAG = "thread_br";

static bool s_started;
static bool s_br_running;
static tbr_role_t s_last_role = TBR_ROLE_DISABLED;
static SemaphoreHandle_t s_job_lock;  // one blocking job at a time
static SemaphoreHandle_t s_job_done;
static int8_t *s_scan_rssi;
static tbr_ping_result_t s_ping;
static tbr_map_t s_map;

#define OT_LOCK() esp_openthread_lock_acquire(portMAX_DELAY)
#define OT_UNLOCK() esp_openthread_lock_release()

static otInstance *ot(void)
{
    return esp_openthread_get_instance();
}

static const char *role_name(tbr_role_t role)
{
    static const char *NAMES[] = {"disabled", "detached", "child", "router", "leader"};
    return NAMES[role];
}

static void on_state_changed(otChangedFlags flags, void *context)
{
    if (flags & OT_CHANGED_THREAD_ROLE) {
        tbr_role_t role = (tbr_role_t)otThreadGetDeviceRole(ot());
        if (role != s_last_role) {
            s_last_role = role;
            events_add("Thread role is now %s", role_name(role));
        }
    }
}

esp_err_t tbr_start(void)
{
    static const esp_openthread_config_t config = {
        .netif_config = ESP_NETIF_DEFAULT_OPENTHREAD(),
        .platform_config =
            {
                .radio_config = {.radio_mode = RADIO_MODE_NATIVE},
                .host_config = {.host_connection_mode = HOST_CONNECTION_MODE_NONE},
                .port_config = {.storage_partition_name = "nvs", .netif_queue_size = 10, .task_queue_size = 10},
            },
    };
    s_job_lock = xSemaphoreCreateMutex();
    s_job_done = xSemaphoreCreateBinary();
    ESP_RETURN_ON_ERROR(esp_openthread_start(&config), TAG, "start");
    s_started = true;
    // Wi-Fi and Thread share one radio. This must be on before Thread starts
    // listening, otherwise Wi-Fi cannot connect.
    ESP_RETURN_ON_ERROR(esp_coex_wifi_i154_enable(), TAG, "coexistence");

    OT_LOCK();
    otSetStateChangedCallback(ot(), on_state_changed, NULL);
    otLinkSetMaxFrameRetriesIndirect(ot(), 3);
    // Only join a network that was stored before. Never invent default credentials.
    otOperationalDatasetTlvs dataset;
    if (otDatasetGetActiveTlvs(ot(), &dataset) == OT_ERROR_NONE) {
        otIp6SetEnabled(ot(), true);
        otThreadSetEnabled(ot(), true);
    } else {
        ESP_LOGI(TAG, "No Thread network stored yet");
    }
    OT_UNLOCK();
    return ESP_OK;
}

esp_err_t tbr_start_border_router(esp_netif_t *backbone, const char *name)
{
    if (!s_started || s_br_running) {
        return ESP_ERR_INVALID_STATE;
    }
    OT_LOCK();
    esp_openthread_set_backbone_netif(backbone);
    esp_openthread_set_meshcop_instance_name(name);
    esp_err_t err = esp_openthread_border_router_init();
    OT_UNLOCK();
    if (err == ESP_OK) {
        s_br_running = true;
        events_add("Border router started");
    }
    return err;
}

void tbr_set_indirect_retries(uint8_t retries)
{
    if (!s_started) {
        return;
    }
    OT_LOCK();
    otLinkSetMaxFrameRetriesIndirect(ot(), retries);
    OT_UNLOCK();
}

const char *tbr_version(void)
{
    return otGetVersionString();
}

void tbr_get_state(tbr_state_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!s_started) {
        return;
    }
    out->started = true;
    out->br_running = s_br_running;
    OT_LOCK();
    otOperationalDatasetTlvs dataset;
    out->has_dataset = otDatasetGetActiveTlvs(ot(), &dataset) == OT_ERROR_NONE;
    out->role = (tbr_role_t)otThreadGetDeviceRole(ot());
    const otExtAddress *ext = otLinkGetExtendedAddress(ot());
    memcpy(out->ext_address, ext->m8, 8);
    if (out->has_dataset) {
        out->channel = otLinkGetChannel(ot());
        strlcpy(out->network_name, otThreadGetNetworkName(ot()), sizeof(out->network_name));
        out->pan_id = otLinkGetPanId(ot());
        memcpy(out->ext_pan_id, otThreadGetExtendedPanId(ot())->m8, 8);
    }
    if (out->role >= TBR_ROLE_CHILD) {
        out->partition_id = otThreadGetPartitionId(ot());
        out->rloc16 = otThreadGetRloc16(ot());
        otNeighborInfoIterator it = OT_NEIGHBOR_INFO_ITERATOR_INIT;
        otNeighborInfo info;
        while (otThreadGetNextNeighborInfo(ot(), &it, &info) == OT_ERROR_NONE) {
            out->neighbors++;
            if (info.mIsChild) {
                out->children++;
            }
        }
        for (uint8_t id = 0; id <= otThreadGetMaxRouterId(ot()); id++) {
            otRouterInfo router;
            if (otThreadGetRouterInfo(ot(), id, &router) == OT_ERROR_NONE && router.mAllocated) {
                out->routers++;
            }
        }
        if (s_br_running) {
            uint32_t age;
            out->other_border_routers = otBorderRoutingCountPeerBrs(ot(), &age);
        }
    }
    OT_UNLOCK();
}

void tbr_get_counters(tbr_counters_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!s_started) {
        return;
    }
    OT_LOCK();
    const otMacCounters *mac = otLinkGetCounters(ot());
    out->tx_total = mac->mTxTotal;
    out->tx_ack_requested = mac->mTxAckRequested;
    out->tx_retry = mac->mTxRetry;
    out->tx_direct_expired = mac->mTxDirectMaxRetryExpiry;
    out->tx_indirect_expired = mac->mTxIndirectMaxRetryExpiry;
    out->tx_err_cca = mac->mTxErrCca;
    out->tx_err_abort = mac->mTxErrAbort;
    out->rx_total = mac->mRxTotal;
    out->rx_err_fcs = mac->mRxErrFcs;
    out->rx_err_other = mac->mRxErrOther;
    const otIpCounters *ip = otThreadGetIp6Counters(ot());
    out->ip_tx = ip->mTxSuccess;
    out->ip_rx = ip->mRxSuccess;
    out->ip_tx_fail = ip->mTxFailure;
    if (s_br_running) {
        const otBorderRoutingCounters *br = otIp6GetBorderRoutingCounters(ot());
        out->routed_in = (uint32_t)(br->mInboundUnicast.mPackets + br->mInboundMulticast.mPackets);
        out->routed_out = (uint32_t)(br->mOutboundUnicast.mPackets + br->mOutboundMulticast.mPackets);
    }
    OT_UNLOCK();
}

// Fills name from the registration with the same address. Lock is held.
static void name_for_address(const otIp6Address *address, char *name, size_t size)
{
    const otSrpServerHost *host = NULL;
    while ((host = otSrpServerGetNextHost(ot(), host)) != NULL) {
        if (otSrpServerHostIsDeleted(host)) {
            continue;
        }
        uint8_t count = 0;
        const otIp6Address *list = otSrpServerHostGetAddresses(host, &count);
        for (uint8_t i = 0; i < count; i++) {
            if (memcmp(list[i].mFields.m8, address->mFields.m8, 16) == 0) {
                strlcpy(name, otSrpServerHostGetFullName(host), size);
                char *dot = strchr(name, '.');
                if (dot) {
                    *dot = 0;
                }
                return;
            }
        }
    }
}

size_t tbr_get_neighbors(tbr_neighbor_t *out, size_t max)
{
    if (!s_started) {
        return 0;
    }
    size_t n = 0;
    OT_LOCK();
    otNeighborInfoIterator it = OT_NEIGHBOR_INFO_ITERATOR_INIT;
    otNeighborInfo info;
    while (n < max && otThreadGetNextNeighborInfo(ot(), &it, &info) == OT_ERROR_NONE) {
        tbr_neighbor_t *e = &out[n++];
        memset(e, 0, sizeof(*e));
        memcpy(e->ext_address, info.mExtAddress.m8, 8);
        e->rloc16 = info.mRloc16;
        e->rssi = info.mAverageRssi;
        e->rssi_last = info.mLastRssi;
        e->link_quality = info.mLinkQualityIn;
        e->is_child = info.mIsChild;
        e->mains_powered = info.mRxOnWhenIdle;
        e->age_s = info.mAge;
        e->frame_error = (uint16_t)((uint32_t)info.mFrameErrorRate * 10000 / 0xffff);
        e->message_error = (uint16_t)((uint32_t)info.mMessageErrorRate * 10000 / 0xffff);
    }
    // Names are known for our own children, whose addresses we hold.
    uint16_t max_children = otThreadGetMaxAllowedChildren(ot());
    for (uint16_t c = 0; c < max_children; c++) {
        otChildInfo child;
        if (otThreadGetChildInfoByIndex(ot(), c, &child) != OT_ERROR_NONE || child.mIsStateRestoring) {
            continue;
        }
        for (size_t i = 0; i < n; i++) {
            if (memcmp(out[i].ext_address, child.mExtAddress.m8, 8) != 0) {
                continue;
            }
            otChildIp6AddressIterator ai = OT_CHILD_IP6_ADDRESS_ITERATOR_INIT;
            otIp6Address address;
            while (out[i].name[0] == 0 && otThreadGetChildNextIp6Address(ot(), c, &ai, &address) == OT_ERROR_NONE) {
                name_for_address(&address, out[i].name, sizeof(out[i].name));
            }
        }
    }
    OT_UNLOCK();
    return n;
}

size_t tbr_get_hosts(tbr_host_t *out, size_t max)
{
    if (!s_started) {
        return 0;
    }
    size_t n = 0;
    OT_LOCK();
    const otSrpServerHost *host = NULL;
    while (n < max && (host = otSrpServerGetNextHost(ot(), host)) != NULL) {
        if (otSrpServerHostIsDeleted(host)) {
            continue;
        }
        tbr_host_t *e = &out[n++];
        memset(e, 0, sizeof(*e));
        strlcpy(e->name, otSrpServerHostGetFullName(host), sizeof(e->name));
        char *dot = strchr(e->name, '.');
        if (dot) {
            *dot = 0;
        }
        uint8_t count = 0;
        const otIp6Address *list = otSrpServerHostGetAddresses(host, &count);
        if (count > 0) {
            otIp6AddressToString(&list[0], e->address, sizeof(e->address));
        }
    }
    OT_UNLOCK();
    return n;
}

size_t tbr_count_hosts(void)
{
    if (!s_started) {
        return 0;
    }
    size_t n = 0;
    OT_LOCK();
    const otSrpServerHost *host = NULL;
    while ((host = otSrpServerGetNextHost(ot(), host)) != NULL) {
        n += !otSrpServerHostIsDeleted(host);
    }
    OT_UNLOCK();
    return n;
}

esp_err_t tbr_get_dataset_tlvs(bool pending, uint8_t *tlvs, size_t *len)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    otOperationalDatasetTlvs d;
    OT_LOCK();
    otError err = pending ? otDatasetGetPendingTlvs(ot(), &d) : otDatasetGetActiveTlvs(ot(), &d);
    OT_UNLOCK();
    if (err != OT_ERROR_NONE) {
        return ESP_ERR_NOT_FOUND;
    }
    memcpy(tlvs, d.mTlvs, d.mLength);
    *len = d.mLength;
    return ESP_OK;
}

static bool is_active(void)
{
    return otThreadGetDeviceRole(ot()) != OT_DEVICE_ROLE_DISABLED;
}

esp_err_t tbr_set_dataset_tlvs(bool pending, const uint8_t *tlvs, size_t len)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    if (len == 0 || len > TBR_TLVS_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    otOperationalDatasetTlvs d = {.mLength = len};
    memcpy(d.mTlvs, tlvs, len);
    otOperationalDataset check;
    OT_LOCK();
    esp_err_t result = ESP_OK;
    if (otDatasetParseTlvs(&d, &check) != OT_ERROR_NONE) {
        result = ESP_ERR_INVALID_ARG;
    } else if (!pending && is_active()) {
        result = ESP_ERR_INVALID_STATE;
    } else {
        otError err = pending ? otDatasetSetPendingTlvs(ot(), &d) : otDatasetSetActiveTlvs(ot(), &d);
        result = err == OT_ERROR_NONE ? ESP_OK : ESP_FAIL;
    }
    OT_UNLOCK();
    if (result == ESP_OK) {
        events_add(pending ? "A pending Thread network change was stored" : "Thread network settings were stored");
    }
    return result;
}

static void from_ot(const otOperationalDataset *d, tbr_dataset_t *out)
{
    memset(out, 0, sizeof(*out));
    const otOperationalDatasetComponents *c = &d->mComponents;
    if (c->mIsActiveTimestampPresent) {
        out->has_active_timestamp = true;
        out->active_seconds = d->mActiveTimestamp.mSeconds;
        out->active_ticks = d->mActiveTimestamp.mTicks;
        out->active_authoritative = d->mActiveTimestamp.mAuthoritative;
    }
    if (c->mIsPendingTimestampPresent) {
        out->has_pending_timestamp = true;
        out->pending_seconds = d->mPendingTimestamp.mSeconds;
        out->pending_ticks = d->mPendingTimestamp.mTicks;
        out->pending_authoritative = d->mPendingTimestamp.mAuthoritative;
    }
    if (c->mIsChannelPresent) {
        out->has_channel = true;
        out->channel = d->mChannel;
    }
    if (c->mIsChannelMaskPresent) {
        out->has_channel_mask = true;
        out->channel_mask = d->mChannelMask;
    }
    if (c->mIsExtendedPanIdPresent) {
        out->has_ext_pan_id = true;
        memcpy(out->ext_pan_id, d->mExtendedPanId.m8, 8);
    }
    if (c->mIsMeshLocalPrefixPresent) {
        out->has_mesh_local_prefix = true;
        memcpy(out->mesh_local_prefix, d->mMeshLocalPrefix.m8, 8);
    }
    if (c->mIsNetworkKeyPresent) {
        out->has_network_key = true;
        memcpy(out->network_key, d->mNetworkKey.m8, 16);
    }
    if (c->mIsNetworkNamePresent) {
        out->has_network_name = true;
        strlcpy(out->network_name, d->mNetworkName.m8, sizeof(out->network_name));
    }
    if (c->mIsPanIdPresent) {
        out->has_pan_id = true;
        out->pan_id = d->mPanId;
    }
    if (c->mIsPskcPresent) {
        out->has_pskc = true;
        memcpy(out->pskc, d->mPskc.m8, 16);
    }
    if (c->mIsDelayPresent) {
        out->has_delay = true;
        out->delay_ms = d->mDelay;
    }
    if (c->mIsSecurityPolicyPresent) {
        const otSecurityPolicy *p = &d->mSecurityPolicy;
        out->has_security_policy = true;
        out->rotation_time = p->mRotationTime;
        out->obtain_network_key = p->mObtainNetworkKeyEnabled;
        out->native_commissioning = p->mNativeCommissioningEnabled;
        out->routers = p->mRoutersEnabled;
        out->external_commissioning = p->mExternalCommissioningEnabled;
        out->commercial_commissioning = p->mCommercialCommissioningEnabled;
        out->autonomous_enrollment = p->mAutonomousEnrollmentEnabled;
        out->network_key_provisioning = p->mNetworkKeyProvisioningEnabled;
        out->toble_link = p->mTobleLinkEnabled;
        out->non_ccm_routers = p->mNonCcmRoutersEnabled;
    }
}

static void apply(const tbr_dataset_t *in, otOperationalDataset *d)
{
    otOperationalDatasetComponents *c = &d->mComponents;
    if (in->has_active_timestamp) {
        c->mIsActiveTimestampPresent = true;
        d->mActiveTimestamp = (otTimestamp){in->active_seconds, in->active_ticks, in->active_authoritative};
    }
    if (in->has_pending_timestamp) {
        c->mIsPendingTimestampPresent = true;
        d->mPendingTimestamp = (otTimestamp){in->pending_seconds, in->pending_ticks, in->pending_authoritative};
    }
    if (in->has_channel) {
        c->mIsChannelPresent = true;
        d->mChannel = in->channel;
    }
    if (in->has_channel_mask) {
        c->mIsChannelMaskPresent = true;
        d->mChannelMask = in->channel_mask;
    }
    if (in->has_ext_pan_id) {
        c->mIsExtendedPanIdPresent = true;
        memcpy(d->mExtendedPanId.m8, in->ext_pan_id, 8);
    }
    if (in->has_mesh_local_prefix) {
        c->mIsMeshLocalPrefixPresent = true;
        memcpy(d->mMeshLocalPrefix.m8, in->mesh_local_prefix, 8);
    }
    if (in->has_network_key) {
        c->mIsNetworkKeyPresent = true;
        memcpy(d->mNetworkKey.m8, in->network_key, 16);
    }
    if (in->has_network_name) {
        c->mIsNetworkNamePresent = true;
        strlcpy(d->mNetworkName.m8, in->network_name, sizeof(d->mNetworkName.m8));
    }
    if (in->has_pan_id) {
        c->mIsPanIdPresent = true;
        d->mPanId = in->pan_id;
    }
    if (in->has_pskc) {
        c->mIsPskcPresent = true;
        memcpy(d->mPskc.m8, in->pskc, 16);
    }
    if (in->has_delay) {
        c->mIsDelayPresent = true;
        d->mDelay = in->delay_ms;
    }
    if (in->has_security_policy) {
        otSecurityPolicy *p = &d->mSecurityPolicy;
        c->mIsSecurityPolicyPresent = true;
        p->mRotationTime = in->rotation_time;
        p->mObtainNetworkKeyEnabled = in->obtain_network_key;
        p->mNativeCommissioningEnabled = in->native_commissioning;
        p->mRoutersEnabled = in->routers;
        p->mExternalCommissioningEnabled = in->external_commissioning;
        p->mCommercialCommissioningEnabled = in->commercial_commissioning;
        p->mAutonomousEnrollmentEnabled = in->autonomous_enrollment;
        p->mNetworkKeyProvisioningEnabled = in->network_key_provisioning;
        p->mTobleLinkEnabled = in->toble_link;
        p->mNonCcmRoutersEnabled = in->non_ccm_routers;
    }
}

esp_err_t tbr_parse_dataset(const uint8_t *tlvs, size_t len, tbr_dataset_t *out)
{
    if (len == 0 || len > TBR_TLVS_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    otOperationalDatasetTlvs t = {.mLength = len};
    memcpy(t.mTlvs, tlvs, len);
    otOperationalDataset d;
    OT_LOCK();
    otError err = otDatasetParseTlvs(&t, &d);
    OT_UNLOCK();
    if (err != OT_ERROR_NONE) {
        return ESP_ERR_INVALID_ARG;
    }
    from_ot(&d, out);
    return ESP_OK;
}

esp_err_t tbr_build_dataset(const tbr_dataset_t *in, const uint8_t *base, size_t base_len, uint8_t *out, size_t *len)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    otOperationalDataset d;
    otOperationalDatasetTlvs t = {0};
    OT_LOCK();
    otError err;
    if (base && base_len && base_len <= TBR_TLVS_MAX) {
        t.mLength = base_len;
        memcpy(t.mTlvs, base, base_len);
        err = otDatasetParseTlvs(&t, &d);
    } else {
        err = otDatasetCreateNewNetwork(ot(), &d);
    }
    if (err == OT_ERROR_NONE) {
        apply(in, &d);
        otDatasetConvertToTlvs(&d, &t);
    }
    OT_UNLOCK();
    if (err != OT_ERROR_NONE) {
        return ESP_FAIL;
    }
    memcpy(out, t.mTlvs, t.mLength);
    *len = t.mLength;
    return ESP_OK;
}

esp_err_t tbr_set_enabled(bool enabled)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    OT_LOCK();
    otError err = OT_ERROR_NONE;
    if (enabled) {
        err = otIp6SetEnabled(ot(), true);
        if (err == OT_ERROR_NONE) {
            err = otThreadSetEnabled(ot(), true);
        }
    } else {
        err = otThreadSetEnabled(ot(), false);
        if (err == OT_ERROR_NONE) {
            err = otIp6SetEnabled(ot(), false);
        }
    }
    OT_UNLOCK();
    return err == OT_ERROR_NONE ? ESP_OK : ESP_FAIL;
}

esp_err_t tbr_create_network(uint8_t channel, const char *name)
{
    tbr_dataset_t d = {0};
    d.has_channel = true;
    d.channel = channel;
    if (name && name[0]) {
        d.has_network_name = true;
        strlcpy(d.network_name, name, sizeof(d.network_name));
    }
    uint8_t tlvs[TBR_TLVS_MAX];
    size_t len = 0;
    ESP_RETURN_ON_ERROR(tbr_build_dataset(&d, NULL, 0, tlvs, &len), TAG, "build");
    ESP_RETURN_ON_ERROR(tbr_set_enabled(false), TAG, "disable");
    ESP_RETURN_ON_ERROR(tbr_set_dataset_tlvs(false, tlvs, len), TAG, "store");
    events_add("Created a new Thread network on channel %u", channel);
    return tbr_set_enabled(true);
}

esp_err_t tbr_erase_dataset(bool pending)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    // OpenThread cannot delete a dataset on its own; an empty one removes it.
    otOperationalDataset empty;
    memset(&empty, 0, sizeof(empty));
    OT_LOCK();
    esp_err_t result = ESP_OK;
    if (!pending && is_active()) {
        result = ESP_ERR_INVALID_STATE;
    } else {
        otError err = pending ? otDatasetSetPending(ot(), &empty) : otDatasetSetActive(ot(), &empty);
        result = err == OT_ERROR_NONE ? ESP_OK : ESP_FAIL;
    }
    OT_UNLOCK();
    return result;
}

esp_err_t tbr_leave(void)
{
    ESP_RETURN_ON_ERROR(tbr_set_enabled(false), TAG, "disable");
    OT_LOCK();
    otError err = otInstanceErasePersistentInfo(ot());
    OT_UNLOCK();
    if (err != OT_ERROR_NONE) {
        return ESP_FAIL;
    }
    events_add("Left the Thread network");
    return ESP_OK;
}

esp_err_t tbr_change_channel(uint8_t channel, uint32_t delay_ms)
{
    if (channel < 11 || channel > 26) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t active[TBR_TLVS_MAX], pending[TBR_TLVS_MAX];
    size_t active_len = 0, len = 0;
    ESP_RETURN_ON_ERROR(tbr_get_dataset_tlvs(false, active, &active_len), TAG, "no network");
    tbr_dataset_t current, change = {0};
    ESP_RETURN_ON_ERROR(tbr_parse_dataset(active, active_len, &current), TAG, "parse");
    change.has_channel = true;
    change.channel = channel;
    change.has_delay = true;
    change.delay_ms = delay_ms;
    change.has_active_timestamp = true;
    change.active_seconds = current.active_seconds + 1;
    change.has_pending_timestamp = true;
    change.pending_seconds = current.active_seconds + 1;
    ESP_RETURN_ON_ERROR(tbr_build_dataset(&change, active, active_len, pending, &len), TAG, "build");
    ESP_RETURN_ON_ERROR(tbr_set_dataset_tlvs(true, pending, len), TAG, "store");
    events_add("Channel change to %u in %lu seconds", channel, (unsigned long)(delay_ms / 1000));
    return ESP_OK;
}

esp_err_t tbr_border_agent_id(uint8_t id[16])
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    otBorderAgentId ba;
    OT_LOCK();
    otError err = otBorderAgentGetId(ot(), &ba);
    OT_UNLOCK();
    if (err != OT_ERROR_NONE) {
        return ESP_FAIL;
    }
    memcpy(id, ba.mId, 16);
    return ESP_OK;
}

// Internal to ESP-IDF: hands a signal measurement to OpenThread. The build fails if it goes away.
void ieee802154_inner_energy_detect_done(int8_t power);

// The radio can drop a measurement, for example when Wi-Fi needs it, and ESP-IDF 5.5.7 then
// reports nothing at all. OpenThread waits for the answer for ever and sends nothing until a
// restart. So after waiting long enough, answer "no measurement" in its place.
static void give_up_measurement(void)
{
    ieee802154_inner_energy_detect_done(OT_RADIO_RSSI_INVALID);
}

static void on_scan_result(otEnergyScanResult *result, void *context)
{
    if (result == NULL) {
        xSemaphoreGive(s_job_done);
    } else if (result->mChannel >= 11 && result->mChannel <= 26 && result->mMaxRssi != OT_RADIO_RSSI_INVALID) {
        s_scan_rssi[result->mChannel - 11] = result->mMaxRssi;
    }
}

#define MEASURE_MS 40
#define MEASURE_TRIES 3
// Wi-Fi drops its connection if it gets no air for a few seconds.
#define PAUSE_MS 700

esp_err_t tbr_energy_scan(int8_t rssi[16])
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_job_lock, portMAX_DELAY);
    // Not the caller's memory: a result that arrives after the timeout must not land there.
    static int8_t levels[16];
    memset(levels, -128, sizeof(levels));
    s_scan_rssi = levels;
    OT_LOCK();
    bool was_up = otIp6IsEnabled(ot());
    if (!was_up) {
        otIp6SetEnabled(ot(), true);
    }
    OT_UNLOCK();
    // One channel at a time, so that a dropped measurement can be repeated. Wi-Fi wins against
    // nearly every measurement, so Thread gets priority, but only while one is running.
    esp_ieee802154_coex_config_t normal = esp_ieee802154_get_coex_config();
    esp_ieee802154_coex_config_t measuring = {IEEE802154_IDLE, IEEE802154_HIGH, IEEE802154_HIGH};
    otError err = OT_ERROR_NONE;
    for (int i = 0; i < 16 && err == OT_ERROR_NONE; i++) {
        for (int attempt = 0; attempt < MEASURE_TRIES && levels[i] == -128 && err == OT_ERROR_NONE; attempt++) {
            vTaskDelay(pdMS_TO_TICKS(PAUSE_MS));
            xSemaphoreTake(s_job_done, 0);
            esp_ieee802154_set_coex_config(measuring);
            OT_LOCK();
            err = otLinkEnergyScan(ot(), 1u << (11 + i), MEASURE_MS, on_scan_result, NULL);
            OT_UNLOCK();
            if (err == OT_ERROR_NONE && xSemaphoreTake(s_job_done, pdMS_TO_TICKS(MEASURE_MS + 300)) != pdTRUE) {
                give_up_measurement();
                if (xSemaphoreTake(s_job_done, pdMS_TO_TICKS(2000)) != pdTRUE) {
                    err = OT_ERROR_BUSY;
                }
            }
            esp_ieee802154_set_coex_config(normal);
        }
    }
    if (!was_up) {
        OT_LOCK();
        otIp6SetEnabled(ot(), false);
        OT_UNLOCK();
    }
    memcpy(rssi, levels, sizeof(levels));
    xSemaphoreGive(s_job_lock);
    return err == OT_ERROR_NONE ? ESP_OK : ESP_FAIL;
}

void tbr_release_stuck_scan(void)
{
    static bool was_scanning;
    // Our own scans hold the lock and look after themselves.
    if (!s_started || xSemaphoreTake(s_job_lock, 0) != pdTRUE) {
        was_scanning = false;
        return;
    }
    bool scanning = false;
    for (int i = 0; i < 20; i++) {
        OT_LOCK();
        scanning = otLinkIsEnergyScanInProgress(ot());
        OT_UNLOCK();
        // A scan of all channels takes a few seconds. One seen twice in a row is stuck.
        if (!scanning || !was_scanning) {
            break;
        }
        if (i == 0) {
            events_add("Released a channel measurement that never finished");
        }
        give_up_measurement();
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    was_scanning = scanning;
    xSemaphoreGive(s_job_lock);
}

static void on_ping_done(const otPingSenderStatistics *stats, void *context)
{
    s_ping.sent = stats->mSentCount;
    s_ping.received = stats->mReceivedCount;
    s_ping.avg_ms = stats->mReceivedCount ? stats->mTotalRoundTripTime / stats->mReceivedCount : 0;
    s_ping.max_ms = stats->mReceivedCount ? stats->mMaxRoundTripTime : 0;
    xSemaphoreGive(s_job_done);
}

esp_err_t tbr_ping_rloc16(uint16_t rloc16, uint16_t count, uint32_t interval_ms, tbr_ping_result_t *out)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    otPingSenderConfig config = {0};
    xSemaphoreTake(s_job_lock, portMAX_DELAY);
    xSemaphoreTake(s_job_done, 0);
    memset(&s_ping, 0, sizeof(s_ping));
    OT_LOCK();
    // Mesh local address of the router locator: prefix + 0000:00ff:fe00:rloc16
    const otMeshLocalPrefix *prefix = otThreadGetMeshLocalPrefix(ot());
    memcpy(config.mDestination.mFields.m8, prefix->m8, 8);
    config.mDestination.mFields.m8[11] = 0xff;
    config.mDestination.mFields.m8[12] = 0xfe;
    config.mDestination.mFields.m8[14] = rloc16 >> 8;
    config.mDestination.mFields.m8[15] = rloc16 & 0xff;
    config.mStatisticsCallback = on_ping_done;
    config.mCount = count;
    config.mInterval = interval_ms;
    config.mSize = 16;
    otError err = otPingSenderPing(ot(), &config);
    OT_UNLOCK();
    bool done = err == OT_ERROR_NONE &&
                xSemaphoreTake(s_job_done, pdMS_TO_TICKS(count * interval_ms + 10000)) == pdTRUE;
    if (!done && err == OT_ERROR_NONE) {
        OT_LOCK();
        otPingSenderStop(ot());
        OT_UNLOCK();
    }
    *out = s_ping;
    xSemaphoreGive(s_job_lock);
    return done ? ESP_OK : ESP_FAIL;
}

static void on_map_router(otError error, otMeshDiagRouterInfo *info, void *context)
{
    if (info && s_map.count < TBR_ROUTERS_MAX) {
        tbr_map_router_t *r = &s_map.routers[s_map.count++];
        memset(r, 0, sizeof(*r));
        memcpy(r->ext_address, info->mExtAddress.m8, 8);
        r->rloc16 = info->mRloc16;
        r->router_id = info->mRouterId;
        r->is_self = info->mIsThisDevice;
        r->is_leader = info->mIsLeader;
        r->is_border_router = info->mIsBorderRouter;
        for (int i = 0; i < TBR_ROUTER_IDS; i++) {
            r->link_quality[i] = info->mLinkQualities[i];
        }
        if (info->mChildIterator) {
            otMeshDiagChildInfo child;
            while (r->child_count < TBR_CHILDREN_MAX &&
                   otMeshDiagGetNextChildInfo(info->mChildIterator, &child) == OT_ERROR_NONE) {
                tbr_map_child_t *c = &r->children[r->child_count++];
                c->rloc16 = child.mRloc16;
                c->link_quality = child.mLinkQuality;
                c->mains_powered = child.mMode.mRxOnWhenIdle;
            }
        }
    }
    if (error != OT_ERROR_PENDING) {
        s_map.running = false;
        s_map.complete = error == OT_ERROR_NONE;
    }
}

esp_err_t tbr_start_map(void)
{
    if (!s_started) {
        return ESP_ERR_INVALID_STATE;
    }
    otMeshDiagDiscoverConfig config = {.mDiscoverChildTable = true};
    OT_LOCK();
    esp_err_t result = ESP_OK;
    if (!s_map.running) {
        s_map.count = 0;
        s_map.complete = false;
        if (otMeshDiagDiscoverTopology(ot(), &config, on_map_router, NULL) == OT_ERROR_NONE) {
            s_map.running = true;
        } else {
            result = ESP_FAIL;
        }
    }
    OT_UNLOCK();
    return result;
}

void tbr_get_map(tbr_map_t *out)
{
    if (!s_started) {
        memset(out, 0, sizeof(*out));
        return;
    }
    OT_LOCK();
    *out = s_map;
    OT_UNLOCK();
}
