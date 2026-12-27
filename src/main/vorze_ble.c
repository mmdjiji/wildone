#include "vorze_ble.h"
#include "vorze_protocol.h"
#include "wildone.h"
#include "local_modes.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "sdkconfig.h"

static const char *TAG = "vorze_ble";
static const char *DEVICE_NAME = "UFO-TW";
static const ble_uuid128_t s_service_uuid = BLE_UUID128_INIT(
    0x0e, 0xb9, 0x55, 0xfd, 0x2e, 0x71, 0xe7, 0x8c,
    0x7f, 0x4b, 0xec, 0x63, 0x11, 0x11, 0xee, 0x40);
static const ble_uuid128_t s_write_uuid = BLE_UUID128_INIT(
    0x0e, 0xb9, 0x55, 0xfd, 0x2e, 0x71, 0xe7, 0x8c,
    0x7f, 0x4b, 0xec, 0x63, 0x22, 0x22, 0xee, 0x40);
/* Custom telemetry extension; it does not change the Vorze write protocol. */
static const ble_uuid128_t s_status_uuid = BLE_UUID128_INIT(
    0x0e, 0xb9, 0x55, 0xfd, 0x2e, 0x71, 0xe7, 0x8c,
    0x7f, 0x4b, 0xec, 0x63, 0x55, 0x55, 0xee, 0x40);

#define STATUS_SIZE 7
#define GEAR_STOPPED 0xff
#define GEAR_UNKNOWN 0xfe
/* [version, completion_sequence, A_gear, A_reverse, B_gear, B_reverse,
 *  driver_error_mask]. Gears 0..9; FF=stopped; FE=unknown after error.
 * Sequence wraps at 256. State describes the last completed motor update,
 * not physical motion or RPM (there is no motor feedback sensor).
 */
static uint8_t s_status[STATUS_SIZE] = {1, 0, GEAR_STOPPED, 0, GEAR_STOPPED, 0, 0};
static portMUX_TYPE s_status_lock = portMUX_INITIALIZER_UNLOCKED;
static uint16_t s_status_handle;

static void publish_status(uint8_t status[STATUS_SIZE])
{
    portENTER_CRITICAL(&s_status_lock);
    status[1] = (uint8_t)(s_status[1] + 1);
    memcpy(s_status, status, STATUS_SIZE);
    portEXIT_CRITICAL(&s_status_lock);
    /* NimBLE schedules notification to subscribed clients in host context.
     * Repeated updates may coalesce; READ always returns the latest snapshot.
     */
    ble_gatts_chr_updated(s_status_handle);
}

static int read_status(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_READ_NOT_PERMITTED;
    }
    uint8_t snapshot[STATUS_SIZE];
    portENTER_CRITICAL(&s_status_lock);
    memcpy(snapshot, s_status, STATUS_SIZE);
    portEXIT_CRITICAL(&s_status_lock);
    return os_mbuf_append(ctxt->om, snapshot, sizeof(snapshot)) == 0
        ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

typedef struct {
    vorze_motor_command_t motors[MOTOR_COUNT];
    bool local;
    local_mode_t mode;
} motor_update_t;

static QueueHandle_t s_updates;
static uint8_t s_addr_type;
static uint16_t s_connection = BLE_HS_CONN_HANDLE_NONE;
static bool s_started;
/* Connection state, mode selection and this event are owned by BLE host. */
static bool s_disconnecting;
static local_mode_t s_local_mode = LOCAL_MODE_STOP;
static struct ble_npl_event s_button_event;

static void request_stop(void)
{
    s_local_mode = LOCAL_MODE_STOP;
    const motor_update_t stop = {.motors = {{.stop = true}, {.stop = true}}};
    xQueueOverwrite(s_updates, &stop);
}

static void handle_button(struct ble_npl_event *event)
{
    if (s_connection != BLE_HS_CONN_HANDLE_NONE) {
        if (s_disconnecting) { return; }
        s_disconnecting = true;
        request_stop();
        int rc = ble_gap_terminate(s_connection, BLE_ERR_REM_USER_CONN_TERM);
        if (rc != 0) {
            s_disconnecting = false;
            ESP_LOGE(TAG, "Button disconnect failed: %d", rc);
        } else {
            ESP_LOGI(TAG, "Button: disconnecting BLE and stopping motors");
        }
        return;
    }
    s_local_mode = (local_mode_t)((s_local_mode + 1) % LOCAL_MODE_COUNT);
    const motor_update_t update = {.local = true, .mode = s_local_mode};
    xQueueOverwrite(s_updates, &update);
    ESP_LOGI(TAG, "Button local mode: %s", local_mode_name(s_local_mode));
}

void vorze_ble_button_pressed(void)
{
    if (s_started) {
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_button_event);
    }
}

static bool same_commands(const vorze_motor_command_t a[MOTOR_COUNT],
                          const vorze_motor_command_t b[MOTOR_COUNT])
{
    for (int i = 0; i < MOTOR_COUNT; ++i) {
        if (a[i].stop != b[i].stop || a[i].reverse != b[i].reverse || a[i].gear != b[i].gear) {
            return false;
        }
    }
    return true;
}

static void motor_task(void *arg)
{
    motor_update_t update;
    bool local_active = false;
    local_mode_t mode = LOCAL_MODE_STOP;
    uint32_t mode_start_ms = 0;
    vorze_motor_command_t previous[MOTOR_COUNT] = {{.stop = true}, {.stop = true}};
    while (1) {
        bool received = xQueueReceive(s_updates, &update,
            local_active ? pdMS_TO_TICKS(20) + 1 : portMAX_DELAY) == pdTRUE;
        const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
        if (received) {
            local_active = update.local;
            mode = update.mode;
            mode_start_ms = now_ms;
        }
        if (local_active) {
            local_mode_render(mode, now_ms - mode_start_ms, update.motors);
        } else if (!received) {
            continue;
        }
        if (local_active && !received && same_commands(update.motors, previous)) {
            continue;
        }
        uint8_t status[STATUS_SIZE] = {1, 0, GEAR_STOPPED, 0, GEAR_STOPPED, 0, 0};
        /* The host never blocks on motor reversal; one worker serializes all
         * driver calls. A one-slot mailbox retains the latest complete pair.
         * Disconnect stop follows an in-flight update (up to two coast delays).
         */
        for (int i = 0; i < MOTOR_COUNT; ++i) {
            const vorze_motor_command_t *cmd = &update.motors[i];
            esp_err_t err = cmd->stop
                ? drv8837_set_sleep((motor_id_t)i, true)
                : wildone_set_gear((motor_id_t)i, cmd->gear, cmd->reverse);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Motor %c command failed: %s; stopping both", 'A' + i, esp_err_to_name(err));
                status[6] |= 1U << i;
                for (int j = 0; j < MOTOR_COUNT; ++j) {
                    esp_err_t stop_err = drv8837_set_sleep((motor_id_t)j, true);
                    status[2 + 2 * j] = stop_err == ESP_OK ? GEAR_STOPPED : GEAR_UNKNOWN;
                    status[3 + 2 * j] = 0;
                    if (stop_err != ESP_OK) { status[6] |= 1U << j; }
                }
                local_active = false;
                break;
            }
            status[2 + 2 * i] = cmd->stop ? GEAR_STOPPED : (uint8_t)cmd->gear;
            status[3 + 2 * i] = !cmd->stop && cmd->reverse;
        }
        memcpy(previous, update.motors, sizeof(previous));
        publish_status(status);
    }
}

static int write_command(uint16_t conn_handle, uint16_t attr_handle,
                         struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR || conn_handle != s_connection || s_disconnecting) {
        return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    }
    uint8_t data[3];
    if (OS_MBUF_PKTLEN(ctxt->om) != sizeof(data)) {
        ESP_LOGW(TAG, "RX handle=%u length=%u (expected 3)", attr_handle,
                 (unsigned)OS_MBUF_PKTLEN(ctxt->om));
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (os_mbuf_copydata(ctxt->om, 0, sizeof(data), data) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    /* Log before decoding/validation so a rejected speed cannot be confused
     * with a zero received from the client. No motor output is changed here. */
    ESP_LOGI(TAG, "RAW %02x %02x %02x | A byte=%u speed=%u reverse=%u | B byte=%u speed=%u reverse=%u | max=%u",
             data[0], data[1], data[2],
             (unsigned)data[1], (unsigned)(data[1] & 0x7f), (unsigned)(data[1] >> 7),
             (unsigned)data[2], (unsigned)(data[2] & 0x7f), (unsigned)(data[2] >> 7),
             (unsigned)VORZE_SPEED_MAX);
    motor_update_t update = {0};
    if (!vorze_decode(data, sizeof(data), update.motors)) {
        ESP_LOGW(TAG, "Rejected frame %02x %02x %02x", data[0], data[1], data[2]);
        return BLE_ATT_ERR_VALUE_NOT_ALLOWED;
    }
    xQueueOverwrite(s_updates, &update);
    ESP_LOGI(TAG, "RX %02x %02x %02x: A=%s%d%s B=%s%d%s", data[0], data[1], data[2],
             update.motors[0].stop ? "stop/" : "gear/", update.motors[0].gear,
             update.motors[0].reverse ? " reverse" : " forward",
             update.motors[1].stop ? "stop/" : "gear/", update.motors[1].gear,
             update.motors[1].reverse ? " reverse" : " forward");
    return 0;
}

static const struct ble_gatt_svc_def s_services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_service_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_write_uuid.u,
                .access_cb = write_command,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &s_status_uuid.u,
                .access_cb = read_status,
                .val_handle = &s_status_handle,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
            },
            {0},
        },
    },
    {0},
};

static int gap_event(struct ble_gap_event *event, void *arg);

static void advertise(void)
{
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t *)DEVICE_NAME;
    fields.name_len = strlen(DEVICE_NAME);
    fields.name_is_complete = 1;
    fields.uuids128 = (ble_uuid128_t *)&s_service_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "Advertising fields failed: %d", rc);
        return;
    }
    const struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = 160,
        .itvl_max = 240,
    };
    rc = ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "Advertising start failed: %d", rc);
    } else {
        ESP_LOGI(TAG, "Advertising %s; waiting for XToys Vorze connection", DEVICE_NAME);
    }
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_connection = event->connect.conn_handle;
            s_disconnecting = false;
            request_stop();
            ESP_LOGI(TAG, "Connected; motors wait for commands");
        } else {
            advertise();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_connection = BLE_HS_CONN_HANDLE_NONE;
        s_disconnecting = false;
        request_stop();
        ESP_LOGI(TAG, "Disconnected; stopping both motors");
        advertise();
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_status_handle) {
            ESP_LOGI(TAG, "Gear status notifications %s",
                     event->subscribe.cur_notify ? "enabled" : "disabled");
            if (event->subscribe.cur_notify) {
                ble_gatts_chr_updated(s_status_handle);
            }
        }
        break;
    default:
        break;
    }
    return 0;
}

static void on_reset(int reason)
{
    s_connection = BLE_HS_CONN_HANDLE_NONE;
    s_disconnecting = false;
    request_stop();
    ESP_LOGE(TAG, "BLE host reset: %d; stopping both motors", reason);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) { rc = ble_hs_id_infer_auto(0, &s_addr_type); }
    if (rc != 0) {
        ESP_LOGE(TAG, "BLE address initialization failed: %d", rc);
        return;
    }
    advertise();
}

static void host_task(void *arg)
{
    nimble_port_run();
    request_stop();
    nimble_port_freertos_deinit();
}

esp_err_t vorze_ble_start(void)
{
    if (s_started) { return ESP_ERR_INVALID_STATE; }
    ESP_LOGI(TAG, "Protocol: header=05; input=0..%u; quarter-cycle=forward/stop/reverse/stop; bit7=invert",
             (unsigned)VORZE_SPEED_MAX);
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase();
        if (err == ESP_OK) { err = nvs_flash_init(); }
    }
    if (err != ESP_OK) { return err; }
    s_updates = xQueueCreate(1, sizeof(motor_update_t));
    if (s_updates == NULL) { return ESP_ERR_NO_MEM; }
    err = nimble_port_init();
    if (err != ESP_OK) {
        vQueueDelete(s_updates);
        s_updates = NULL;
        return err;
    }
    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_svc_gap_device_name_set(DEVICE_NAME);
    if (rc == 0) { rc = ble_gatts_count_cfg(s_services); }
    if (rc == 0) { rc = ble_gatts_add_svcs(s_services); }
    if (rc != 0) {
        nimble_port_deinit();
        vQueueDelete(s_updates);
        s_updates = NULL;
        return ESP_FAIL;
    }
    if (xTaskCreate(motor_task, "vorze_motors", 4096, NULL, 5, NULL) != pdPASS) {
        nimble_port_deinit();
        vQueueDelete(s_updates);
        s_updates = NULL;
        return ESP_ERR_NO_MEM;
    }
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_npl_event_init(&s_button_event, handle_button, NULL);
    s_started = true;
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
