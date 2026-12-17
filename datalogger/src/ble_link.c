#include "ble_link.h"

#include "esp_log.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "host/ble_hs_adv.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "ble_link";
#define DEVICE_NAME "Solana-Datalogger"
#define BLE_LINE_MAX   512
#define CMD_QUEUE_DEPTH 4
#define SCAN_MAX_USERS 64

/* Nordic UART Service: phone/PC serial terminals auto-detect it. */
static const ble_uuid128_t nus_svc_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t nus_rx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t nus_tx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static uint16_t s_tx_handle;
static uint8_t s_own_addr_type;
static volatile bool s_synced;
static volatile uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static volatile bool s_subscribed;

static QueueHandle_t s_cmd_q;
static char s_rx_line[BLE_LINE_MAX];
static size_t s_rx_len;

static SemaphoreHandle_t s_scan_done;
static SemaphoreHandle_t s_scan_mux;
static volatile bool s_scanning;
static dl_ble_t *s_scan_out;
static size_t s_scan_max;
static size_t s_scan_count;
static uint32_t s_scan_total;

static int ble_link_gap_event(struct ble_gap_event *event, void *arg);

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint8_t buf[BLE_LINE_MAX];
        uint16_t len = 0;
        uint16_t om_len = OS_MBUF_PKTLEN(ctxt->om);
        if (om_len >= sizeof(buf)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &len) != 0)
            return BLE_ATT_ERR_UNLIKELY;

        for (uint16_t i = 0; i < len; i++) {
            char c = (char)buf[i];
            if (c == '\r') continue;
            if (c == '\n') {
                if (s_rx_len > 0) {
                    s_rx_line[s_rx_len] = '\0';
                    if (s_cmd_q && xQueueSend(s_cmd_q, s_rx_line, 0) != pdTRUE)
                        ESP_LOGW(TAG, "command queue full");
                    s_rx_len = 0;
                }
            } else if (s_rx_len < sizeof(s_rx_line) - 1) {
                s_rx_line[s_rx_len++] = c;
            }
        }
        return 0;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        const char *empty = "";
        os_mbuf_append(ctxt->om, empty, 0);
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &nus_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &nus_rx_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &nus_tx_uuid.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ,
                .val_handle = &s_tx_handle,
            },
            { 0 },
        },
    },
    { 0 },
};

static void ble_link_advertise(void)
{
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t *)DEVICE_NAME;
    fields.name_len = (uint8_t)strlen(DEVICE_NAME);
    fields.name_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "adv_set_fields rc=%d", rc);
        return;
    }
    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &params,
                           ble_link_gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "adv_start rc=%d", rc);
    } else if (rc == 0) {
        ESP_LOGI(TAG, "advertising started as %s", DEVICE_NAME);
    }
}

static void ble_link_ensure_advertising(void)
{
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE && !ble_gap_adv_active()) {
        ble_link_advertise();
    }
}

static void ble_link_on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0) {
        ESP_LOGW(TAG, "ensure_addr failed");
    }
    if (ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) {
        ESP_LOGW(TAG, "id_infer_auto failed");
    }
    s_synced = true;
    ble_link_advertise();
    ESP_LOGI(TAG, "NimBLE synced; advertising as %s", DEVICE_NAME);
}

static void ble_link_on_reset(int reason)
{
    s_synced = false;
    ESP_LOGW(TAG, "NimBLE reset: %d", reason);
}

static void ble_link_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static void scan_handle_disc(const struct ble_gap_disc_desc *disc)
{
    if (!s_scan_out || !s_scanning) return;

    char addr[DL_ADDR_MAX];
    snprintf(addr, sizeof(addr), "%02x:%02x:%02x:%02x:%02x:%02x",
             disc->addr.val[5], disc->addr.val[4], disc->addr.val[3],
             disc->addr.val[2], disc->addr.val[1], disc->addr.val[0]);

    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    bool parsed = ble_hs_adv_parse_fields(&fields, disc->data,
                                          disc->length_data) == 0;

    int idx = -1;
    for (size_t i = 0; i < s_scan_count; i++) {
        if (strcmp(s_scan_out[i].addr, addr) == 0) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        s_scan_total++;
        if (s_scan_count >= s_scan_max) return;
        idx = (int)s_scan_count++;
        dl_ble_t *d = &s_scan_out[idx];
        memset(d, 0, sizeof(*d));
        strlcpy(d->addr, addr, sizeof(d->addr));
        d->addr_type = disc->addr.type;
        d->rssi = disc->rssi;
        d->adv_len = disc->length_data > DL_ADV_MAX ? DL_ADV_MAX
                                                    : disc->length_data;
        if (d->adv_len) memcpy(d->adv, disc->data, d->adv_len);
        if (parsed && fields.name && fields.name_len) {
            size_t n = fields.name_len;
            if (n >= sizeof(d->name)) n = sizeof(d->name) - 1;
            memcpy(d->name, fields.name, n);
            d->name[n] = '\0';
        }
        return;
    }

    dl_ble_t *d = &s_scan_out[idx];
    if (disc->rssi > d->rssi) d->rssi = disc->rssi;
    if (parsed && fields.name && fields.name_len && d->name[0] == '\0') {
        size_t n = fields.name_len;
        if (n >= sizeof(d->name)) n = sizeof(d->name) - 1;
        memcpy(d->name, fields.name, n);
        d->name[n] = '\0';
    }
    if (disc->length_data > d->adv_len) {
        d->adv_len = disc->length_data > DL_ADV_MAX ? DL_ADV_MAX
                                                    : disc->length_data;
        memcpy(d->adv, disc->data, d->adv_len);
    }
}

static int ble_link_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        if (s_scanning) scan_handle_disc(&event->disc);
        return 0;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (s_scanning) {
            s_scanning = false;
            xSemaphoreGive(s_scan_done);
        }
        /* Keep advertising alive even if a scan round disturbed it. */
        ble_link_ensure_advertising();
        return 0;
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_subscribed = false;
            ESP_LOGI(TAG, "client connected (handle=%u)",
                     event->connect.conn_handle);
        } else {
            ble_link_advertise();
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_subscribed = false;
        ESP_LOGI(TAG, "client disconnected (reason=%d)",
                 event->disconnect.reason);
        ble_link_advertise();
        return 0;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_tx_handle) {
            s_subscribed = event->subscribe.cur_notify;
            ESP_LOGI(TAG, "NUS TX %s", s_subscribed ? "subscribed"
                                                    : "unsubscribed");
        }
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) ble_link_advertise();
        return 0;
    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "ATT MTU=%u", event->mtu.value);
        return 0;
    default:
        return 0;
    }
}

esp_err_t ble_link_init(void)
{
    s_cmd_q = xQueueCreate(CMD_QUEUE_DEPTH, BLE_LINE_MAX);
    s_scan_done = xSemaphoreCreateBinary();
    s_scan_mux = xSemaphoreCreateMutex();
    if (!s_cmd_q || !s_scan_done || !s_scan_mux) return ESP_ERR_NO_MEM;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.sync_cb = ble_link_on_sync;
    ble_hs_cfg.reset_cb = ble_link_on_reset;
    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_count_cfg rc=%d", rc);
        return ESP_FAIL;
    }
    rc = ble_gatts_add_svcs(gatt_svcs);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gatts_add_svcs rc=%d", rc);
        return ESP_FAIL;
    }
    rc = ble_svc_gap_device_name_set(DEVICE_NAME);
    if (rc != 0) {
        ESP_LOGW(TAG, "device_name_set rc=%d", rc);
    }
    nimble_port_freertos_init(ble_link_host_task);
    return ESP_OK;
}

bool ble_link_is_ready(void) { return s_synced; }
bool ble_link_is_connected(void)
{
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE;
}
bool ble_link_is_subscribed(void)
{
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE && s_subscribed;
}

bool ble_link_pop_line(char *out, size_t max, TickType_t wait)
{
    if (!out || max == 0 || !s_cmd_q) return false;
    char buf[BLE_LINE_MAX];
    if (xQueueReceive(s_cmd_q, buf, wait) != pdTRUE) return false;
    strlcpy(out, buf, max);
    return true;
}

esp_err_t ble_link_send(const char *data, size_t len)
{
    if (!data || len == 0) return ESP_OK;
    uint16_t conn = s_conn_handle;
    if (conn == BLE_HS_CONN_HANDLE_NONE || !s_subscribed)
        return ESP_ERR_INVALID_STATE;

    uint16_t mtu = ble_att_mtu(conn);
    size_t chunk = (mtu > 3) ? (size_t)(mtu - 3) : 20;
    if (chunk > 244) chunk = 244;

    size_t off = 0;
    while (off < len) {
        size_t n = len - off;
        if (n > chunk) n = chunk;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(data + off, (uint16_t)n);
        if (!om) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        int rc = ble_gatts_notify_custom(conn, s_tx_handle, om);
        if (rc != 0) {
            if (rc == BLE_HS_ENOMEM || rc == BLE_HS_EBUSY || rc == BLE_HS_EAGAIN) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            ESP_LOGW(TAG, "notify failed rc=%d", rc);
            return ESP_FAIL;
        }
        off += n;
        vTaskDelay(pdMS_TO_TICKS(4));
    }
    return ESP_OK;
}

esp_err_t ble_link_scan(uint32_t duration_ms, dl_ble_t *out, size_t max,
                        size_t *count, uint32_t *total_seen)
{
    if (!out || !count || !total_seen) return ESP_ERR_INVALID_ARG;
    *count = 0;
    *total_seen = 0;
    if (!s_synced) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_scan_mux, pdMS_TO_TICKS(2000)) != pdTRUE)
        return ESP_ERR_TIMEOUT;

    s_scan_out = out;
    s_scan_max = max;
    s_scan_count = 0;
    s_scan_total = 0;
    xSemaphoreTake(s_scan_done, 0);

    struct ble_gap_disc_params dp;
    memset(&dp, 0, sizeof(dp));
    dp.itvl = 0x50;
    dp.window = 0x50;
    dp.passive = 0;           /* active scan: solicit names via scan rsp */
    dp.filter_duplicates = 0; /* merge ourselves; keep scan responses */

    s_scanning = true;
    int rc = ble_gap_disc(s_own_addr_type, (int32_t)duration_ms, &dp,
                          ble_link_gap_event, NULL);
    if (rc != 0) {
        s_scanning = false;
        s_scan_out = NULL;
        xSemaphoreGive(s_scan_mux);
        ESP_LOGW(TAG, "ble_gap_disc rc=%d", rc);
        return ESP_FAIL;
    }

    bool completed = xSemaphoreTake(s_scan_done,
                                    pdMS_TO_TICKS(duration_ms + 1500)) == pdTRUE;
    if (!completed) {
        ble_gap_disc_cancel();
        completed = xSemaphoreTake(s_scan_done, pdMS_TO_TICKS(1000)) == pdTRUE;
    }
    if (!completed) {
        ESP_LOGW(TAG, "BLE scan did not complete cleanly");
        s_scanning = false;
    }
    *count = s_scan_count;
    *total_seen = s_scan_total;
    s_scan_out = NULL;
    xSemaphoreGive(s_scan_mux);
    return completed ? ESP_OK : ESP_ERR_TIMEOUT;
}
