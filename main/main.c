#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <esp_system.h>
#include <esp_log.h>
#include <esp_err.h>
#include <string.h>
#include "driver/i2c_master.h"

#include "hardware.h"
#include "relay.h"
#include "settings.h"
#include "wifi_manager.h"
#include "captive_portal.h"
#include "time_sync.h"
#include "ota_server.h"
#include "status_led.h"

static const char* TAG = "main";

static bool s_wifi_connected     = false;
static bool s_status_normal_set  = false;

/* ── Override State ──────────────────────────────────────────────────── */
// Logic to temporarily ignore the schedule when a user manually toggles a relay.
// This is now managed per-relay using bitmasks.
static uint8_t s_override_active = 0; // Bitmask: 1 if override is active for the relay
static uint8_t s_override_state = 0; // Bitmask: desired state during override
static uint8_t s_override_base_schedule = 0; // Bitmask: schedule state at the moment of activation
static uint8_t s_override_base_valid = 0; // Bitmask: 1 if base schedule state has been captured

void ws_broadcast_all_relay_states(void);
static void leds_update(void);


void relay_override_set(uint8_t relay_index, bool on)
{
    if (relay_index >= NUM_RELAYS) return;

    s_override_active |= (1 << relay_index);
    s_override_base_valid &= ~(1 << relay_index);

    if (on) {
        s_override_state |= (1 << relay_index);
    } else {
        s_override_state &= ~(1 << relay_index);
    }

    relay_set_state(relay_index, on);
    leds_update();
    ws_broadcast_all_relay_states();
    ESP_LOGI(TAG, "Override active for relay %d: state %s", relay_index + 1, on ? "ON" : "OFF");
}

bool relay_override_is_active(uint8_t relay_index)
{
    if (relay_index >= NUM_RELAYS) return false;
    return (s_override_active >> relay_index) & 1;
}

void relay_override_cancel(uint8_t relay_index)
{
    if (relay_index >= NUM_RELAYS) return;
    s_override_active &= ~(1 << relay_index);
    ws_broadcast_all_relay_states();
    ESP_LOGI(TAG, "Override for relay %d cancelled by user", relay_index + 1);
}

/* ── PCF8574 I2C ─────────────────────────────────────────────────────────── */
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_pcf_switches;
static i2c_master_dev_handle_t s_pcf_leds;

static void pcf8574_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .i2c_port          = I2C_NUM_0,
        .scl_io_num        = I2C_SCL_GPIO,
        .sda_io_num        = I2C_SDA_GPIO,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));

    i2c_device_config_t sw_dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = PCF8574_ADDR_SWITCHES,
        .scl_speed_hz    = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &sw_dev, &s_pcf_switches));

    i2c_device_config_t led_dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = PCF8574_ADDR_LEDS,
        .scl_speed_hz    = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &led_dev, &s_pcf_leds));

    // Schakelaar-chip: alle pinnen hoog (quasi-bidirectionele input met pull-up)
    uint8_t all_high = 0xFF;
    ESP_ERROR_CHECK(i2c_master_transmit(s_pcf_switches, &all_high, 1, 50));

    // LED-chip: alle LED's uit (active low: PCF8574 sinkt stroom, 0 = aan)
    uint8_t all_off = 0xFF;
    ESP_ERROR_CHECK(i2c_master_transmit(s_pcf_leds, &all_off, 1, 50));
}

// Bedrading LED-chip: VCC -> weerstand -> LED -> PCF8574-pin (active low, sinkt stroom)
static void leds_update(void)
{
    uint8_t data = ~relay_get_all_states();
    i2c_master_transmit(s_pcf_leds, &data, 1, 50);
}

/* ── Switch Task ─────────────────────────────────────────────────────────── */
static void switch_task(void *arg)
{
    // Lees beginstatus; pas toe zonder override zodat het schema kan sturen
    uint8_t port = 0xFF;
    i2c_master_receive(s_pcf_switches, &port, 1, 50);
    uint8_t debounced = ~port; // invert: PCF8574-pin laag = schakelaar gesloten = actief

    for (int i = 0; i < NUM_RELAYS; i++)
        relay_set_state(i, (debounced >> i) & 1);
    leds_update();

    uint8_t last_raw = debounced;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));

        port = 0xFF;
        if (i2c_master_receive(s_pcf_switches, &port, 1, 50) != ESP_OK)
            continue;
        uint8_t raw = ~port;

        // Accepteer verandering pas na 2 opeenvolgende gelijke metingen (100ms debounce)
        if (raw == last_raw) {
            uint8_t changed = raw ^ debounced;
            for (int i = 0; i < NUM_RELAYS; i++) {
                if ((changed >> i) & 1) {
                    bool on = (raw >> i) & 1;
                    relay_override_set(i, on);
                    ESP_LOGI(TAG, "Schakelaar %d -> %s", i + 1, on ? "AAN" : "UIT");
                }
            }
            debounced = raw;
        }
        last_raw = raw;
    }
}

/* ── Schedule Check ────────────────────────────────────────────────────── */
static void check_relay_schedule(void)
{
    if (!time_sync_is_synced()) return;

    struct tm t;
    time_sync_get_localtime(&t);

    int dow = (t.tm_wday + 6) % 7;
    int now_min = t.tm_hour * 60 + t.tm_min;

    const settings_t* cfg = settings_get();
    bool state_changed = false;

    for (int i = 0; i < NUM_RELAYS; i++) {
        const relay_schedule_t* relay_sched = &cfg->schedules[i];
        const day_schedule_t* day = &relay_sched->days[dow];
        bool is_override = (s_override_active >> i) & 1;

        bool should_be_on = false;
        if (day->enabled) {
            int on_min = day->on_hour * 60 + day->on_min;
            int off_min = day->off_hour * 60 + day->off_min;
            if (on_min < off_min) {
                should_be_on = (now_min >= on_min && now_min < off_min);
            } else {
                should_be_on = (now_min >= on_min || now_min < off_min);
            }
        }

        bool current_state = relay_get_state(i);
        bool new_state = current_state;

        if (is_override) {
            bool base_valid = (s_override_base_valid >> i) & 1;
            if (!base_valid) {
                if (should_be_on) { s_override_base_schedule |= (1 << i); }
                else { s_override_base_schedule &= ~(1 << i); }
                s_override_base_valid |= (1 << i);
            } else {
                bool base_schedule_state = (s_override_base_schedule >> i) & 1;
                if (should_be_on != base_schedule_state) {
                    ESP_LOGI(TAG, "Schedule transition on relay %d: override cancelled.", i + 1);
                    s_override_active &= ~(1 << i);
                    new_state = should_be_on;
                }
            }
        } else {
            new_state = should_be_on;
        }

        if (current_state != new_state) {
            relay_set_state(i, new_state);
            state_changed = true;
        }
    }

    if (state_changed) {
        leds_update();
        ws_broadcast_all_relay_states();
    }
}

/* ── WiFi Event Callback ─────────────────────────────────────────────── */
static void wifi_event_cb(wifi_mgr_event_t event, void* arg)
{
    switch (event) {
    case WIFI_MGR_EVENT_CONNECTED:
        ESP_LOGI(TAG, "WiFi connected");
        s_wifi_connected = true;
        status_led_set(STATUS_TIME_NOT_SYNCED);
        time_sync_init();
        ota_server_start();
        break;
    case WIFI_MGR_EVENT_NO_CREDENTIALS:
        ESP_LOGW(TAG, "No credentials - starting captive portal");
        status_led_set(STATUS_NO_WIFI_CREDS);
        wifi_manager_start_ap();
        captive_portal_start();
        break;
    case WIFI_MGR_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "WiFi disconnected");
        s_wifi_connected = false;
        s_status_normal_set = false;
        status_led_set(STATUS_WIFI_DISCONNECTED);
        break;
    default:
        break;
    }
}

/* ── Entry Point ─────────────────────────────────────────────────────── */
void app_main(void)
{
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(relay_init());
    status_led_init();
    pcf8574_init();

    xTaskCreate(switch_task, "switch_task", 4096, NULL, 5, NULL);

    ESP_ERROR_CHECK(wifi_manager_init(wifi_event_cb));
    ESP_ERROR_CHECK(wifi_manager_start());

    ESP_LOGI(TAG, "Initialization complete. Starting main loop.");

    while (true) {
        if (!s_status_normal_set && s_wifi_connected && time_sync_is_synced()) {
            status_led_set(STATUS_NORMAL);
            s_status_normal_set = true;
        }
        check_relay_schedule();
        vTaskDelay(pdMS_TO_TICKS(5 * 1000));
    }
}
