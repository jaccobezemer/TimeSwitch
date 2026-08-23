#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#include <esp_system.h>
#include <esp_log.h>
#include <esp_err.h>
#include <string.h>
#include "driver/i2c_master.h"
#include "driver/gpio.h"

#include "hardware.h"
#include "relay.h"
#include "settings.h"
#include "wifi_manager.h"
#include "captive_portal.h"
#include "time_sync.h"
#include "ota_server.h"
#include "status_led.h"
#include "display.h"
#include "rtc.h"
#include "button_gpio.h"
#include "iot_button.h"

static const char* TAG = "main";

static bool s_wifi_connected = false;
static bool s_wifi_no_creds  = false;
static bool s_wifi_skipped   = false; // true als WiFi bewust niet gestart (standalone modus)

static void update_status_led(void);

static void wifi_startup_task(void *arg)
{
    time_sync_init();
    ota_server_start();
    update_status_led();
    vTaskDelete(NULL);
}

static void update_status_led(void)
{
    if (!time_sync_is_synced()) {
        status_led_set(STATUS_RTC_INVALID);
    } else if (s_wifi_no_creds) {
        status_led_set(STATUS_NO_WIFI_CREDS);
    } else if (!s_wifi_skipped && !s_wifi_connected) {
        status_led_set(STATUS_WIFI_DISCONNECTED);
    } else {
        status_led_set(STATUS_NORMAL);
    }
}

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
    display_update_relay_states();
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

/* ── MCP23017 I2C ────────────────────────────────────────────────────────── */
// Registers (IOCON.BANK=0, default layout)
#define MCP23017_IODIRA   0x00
#define MCP23017_IODIRB   0x01
#define MCP23017_GPINTENA 0x04
#define MCP23017_INTCONA  0x08
#define MCP23017_GPPUA    0x0C
#define MCP23017_GPIOA    0x12
#define MCP23017_GPIOB    0x13

static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_mcp23017;
static TaskHandle_t            s_switch_task_handle;
static SemaphoreHandle_t       s_i2c_mutex = NULL;

static esp_err_t mcp_write_reg(uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = { reg, value };
    xSemaphoreTake(s_i2c_mutex, portMAX_DELAY);
    esp_err_t ret = i2c_master_transmit(s_mcp23017, buf, sizeof(buf), 50);
    xSemaphoreGive(s_i2c_mutex);
    return ret;
}

static esp_err_t mcp_read_reg(uint8_t reg, uint8_t *value)
{
    xSemaphoreTake(s_i2c_mutex, portMAX_DELAY);
    esp_err_t ret = i2c_master_transmit_receive(s_mcp23017, &reg, 1, value, 1, 50);
    xSemaphoreGive(s_i2c_mutex);
    return ret;
}

static void IRAM_ATTR mcp23017_isr_handler(void *arg)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(s_switch_task_handle, &woken);
    portYIELD_FROM_ISR(woken);
}

static bool s_mcp23017_present = false;

// Geeft false terug als de chip niet reageert (bv. bedieningsprintje nog niet
// aangesloten) zonder het apparaat te laten crashen — relais/schema blijven werken.
static bool mcp23017_init(void)
{
    s_i2c_mutex = xSemaphoreCreateMutex();

    i2c_master_bus_config_t bus_cfg = {
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .i2c_port          = I2C_NUM_0,
        .scl_io_num        = I2C_SCL_GPIO,
        .sda_io_num        = I2C_SDA_GPIO,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = MCP23017_ADDR,
        .scl_speed_hz    = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_mcp23017));

    esp_err_t err = ESP_OK;
    err |= mcp_write_reg(MCP23017_IODIRA,   0xFF); // PORTA: schakelaars = input
    err |= mcp_write_reg(MCP23017_GPPUA,    0xFF); // PORTA: interne pull-up aan
    err |= mcp_write_reg(MCP23017_INTCONA,  0x00); // interrupt bij wijziging t.o.v. vorige waarde
    err |= mcp_write_reg(MCP23017_GPINTENA, 0xFF); // interrupt-on-change aan voor alle PORTA-pinnen
    err |= mcp_write_reg(MCP23017_IODIRB,   0x00); // PORTB: LED's = output
    err |= mcp_write_reg(MCP23017_GPIOB,    0xFF); // PORTB: alle LED's uit

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "MCP23017 reageert niet (bedieningsprintje aangesloten?) — schakelaars/LED's overgeslagen");
        i2c_master_bus_rm_device(s_mcp23017);
        s_mcp23017 = NULL;
        return false;
    }

    // INTA: active low, push-pull. Lezen van GPIOA wist de interrupt.
    gpio_config_t int_cfg = {
        .pin_bit_mask = 1ULL << MCP23017_INT_GPIO,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .intr_type    = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&int_cfg));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(MCP23017_INT_GPIO, mcp23017_isr_handler, NULL));
    return true;
}

// Bedrading LED's: VCC -> weerstand -> LED -> PORTB-pin (active low, pin sinkt stroom)
static void leds_update(void)
{
    if (!s_mcp23017_present) return;
    mcp_write_reg(MCP23017_GPIOB, ~relay_get_all_states());
}

/* ── Switch Task ─────────────────────────────────────────────────────────── */
static void switch_task(void *arg)
{
    s_switch_task_handle = xTaskGetCurrentTaskHandle();

    // Lees beginstatus (wist ook een eventuele latente interrupt).
    // Schakelaars die bij boot AAN staan worden als override geregistreerd,
    // zodat het relais ingeschakeld blijft totdat het schema overgaat.
    uint8_t port = 0xFF;
    mcp_read_reg(MCP23017_GPIOA, &port);
    uint8_t debounced = ~port; // invert: PORTA-pin laag = schakelaar gesloten = actief

    for (int i = 0; i < NUM_RELAYS; i++) {
        if ((debounced >> i) & 1)
            relay_override_set(i, true);
    }
    leds_update();

    while (true) {
        // Wacht op interrupt vanaf de MCP23017 (geen polling)
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(20)); // laat contactbounce uitdempen

        port = 0xFF;
        if (mcp_read_reg(MCP23017_GPIOA, &port) != ESP_OK) // leest + wist de interrupt
            continue;
        uint8_t raw = ~port;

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
    display_update_relay_states();
}

// Called on every valid time update (NTP sync or manual web UI entry) —
// writes the new time back to the RTC to keep it in sync.
static void on_time_synced_cb(const struct tm *t)
{
    if (rtc_set_time(t)) {
        ESP_LOGI(TAG, RTC_NAME " updated");
    }
    update_status_led();
}

// Start AP + captive portal + volledige webinterface. Gebruikt bij ontbrekende
// Volledige web UI via AP — aangeroepen via long press actionbutton.
// Captive portal wordt hier NIET gestart (poort 80 conflict); alleen ota_server.
static bool s_ap_active      = false;
static bool s_ap_manual      = false; // AP started via long press (not captive portal)
static bool s_url_qr_showing = false;

static void activate_ap_mode(void)
{
    s_wifi_no_creds = true;
    s_ap_active     = true;
    s_ap_manual     = true;
    wifi_manager_start_ap();
    ota_server_start();
    update_status_led();
    display_show_qr_ap();
}

static void deactivate_ap_mode(void)
{
    s_ap_active     = false;
    s_ap_manual     = false;
    s_wifi_no_creds = false;
    wifi_manager_stop_ap();
    display_hide_qr_ap();
    update_status_led();
    ESP_LOGI(TAG, "AP modus gestopt");
}

/* ── WiFi Event Callback ─────────────────────────────────────────────── */
static void wifi_event_cb(wifi_mgr_event_t event, void* arg)
{
    switch (event) {
    case WIFI_MGR_EVENT_CONNECTED:
        ESP_LOGI(TAG, "WiFi connected");
        s_wifi_connected = true;
        s_wifi_no_creds  = false;
        xTaskCreate(wifi_startup_task, "wifi_startup", 4096, NULL, 5, NULL);
        break;
    case WIFI_MGR_EVENT_NO_CREDENTIALS:
        // Alleen relevant als WiFi-modus = altijd verbinden (mode 1).
        // In standalone modus (mode 0) wordt wifi_manager_start() niet aangeroepen,
        // dus dit event treedt in de praktijk nooit op.
        if (settings_get()->wifi_mode == 1) {
            ESP_LOGW(TAG, "No credentials - captive portal starten voor WiFi-setup");
            s_wifi_no_creds  = true;
            s_ap_active      = true;
            wifi_manager_start_ap();
            captive_portal_start();
            update_status_led();
            display_show_qr_ap();
        }
        break;
    case WIFI_MGR_EVENT_AP_STA_CONNECTED:
        // A client joined our AP — hide the QR screen so the home screen is visible
        // while the device is being configured. LED keeps blinking blue (AP still active).
        display_hide_qr_ap();
        break;
    case WIFI_MGR_EVENT_AP_STA_DISCONNECTED:
        // In standalone mode the AP was started manually for a single configuration
        // session — shut it down when the client leaves. In no-credentials mode
        // (s_wifi_no_creds) keep the AP up so the user can reconnect and try again.
        if (s_ap_active && s_ap_manual) {
            ESP_LOGI(TAG, "Client disconnected — shutting down standalone AP");
            deactivate_ap_mode();
        }
        break;
    case WIFI_MGR_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "WiFi disconnected");
        s_wifi_connected = false;
        update_status_led();
        break;
    default:
        break;
    }
}

/* ── Actionbutton (BOOT-knop) ───────────────────────────────────────────── */
static void button_single_click_cb(void *arg, void *data)
{
    display_next_page();
}

static void button_long_press_cb(void *arg, void *data)
{
    if (s_ap_active) {
        ESP_LOGI(TAG, "Long press — AP modus uitschakelen");
        deactivate_ap_mode();
    } else if (s_url_qr_showing) {
        ESP_LOGI(TAG, "Long press — URL QR verbergen");
        display_hide_qr_ap();
        s_url_qr_showing = false;
    } else if (s_wifi_connected) {
        const char *ip = wifi_manager_get_ip_str();
        if (ip) {
            char url[32];
            snprintf(url, sizeof(url), "http://%s/", ip);
            ESP_LOGI(TAG, "Long press — URL QR tonen: %s", url);
            display_show_qr_url(url);
            s_url_qr_showing = true;
        }
    } else {
        ESP_LOGI(TAG, "Long press — AP + webserver handmatig geactiveerd");
        activate_ap_mode();
    }
}

static void register_button(gpio_num_t gpio)
{
    button_config_t btn_cfg = {0};
    button_gpio_config_t gpio_cfg = {
        .gpio_num     = gpio,
        .active_level = 0,
    };
    button_handle_t btn;
    if (iot_button_new_gpio_device(&btn_cfg, &gpio_cfg, &btn) != ESP_OK) {
        ESP_LOGW(TAG, "Button init failed (GPIO %d)", gpio);
        return;
    }
    button_event_args_t long_press_args = { .long_press.press_time = 2000 };
    iot_button_register_cb(btn, BUTTON_SINGLE_CLICK,    NULL,            button_single_click_cb, NULL);
    iot_button_register_cb(btn, BUTTON_LONG_PRESS_START, &long_press_args, button_long_press_cb,  NULL);
}

static void action_button_init(void)
{
    register_button(ACTION_BUTTON_GPIO);
    register_button(EXT_BUTTON_GPIO);
}

/* ── Entry Point ─────────────────────────────────────────────────────── */
void app_main(void)
{
    ESP_ERROR_CHECK(settings_init());
    ESP_ERROR_CHECK(relay_init());
    status_led_init();
    display_init();
    display_set_backlight(settings_get()->backlight_pct);
    display_show_home();
    action_button_init();
    s_mcp23017_present = mcp23017_init();

    if (s_mcp23017_present) {
        xTaskCreate(switch_task, "switch_task", 4096, NULL, 5, NULL);
    }

    // RTC shares the I2C bus with the MCP23017; provides time as fallback until
    // WiFi/NTP is available. Updated whenever NTP syncs or manual entry succeeds.
    if (rtc_init(s_i2c_bus)) {
        struct tm rtc_time;
        bool valid = !rtc_was_halted()
                  && rtc_get_time(&rtc_time)
                  && rtc_time_is_plausible(&rtc_time);
        if (valid) {
            time_sync_set_from_rtc(&rtc_time);
        } else {
            ESP_LOGW(TAG, RTC_NAME " time unreliable or never set — waiting for manual entry or NTP");
        }
        time_sync_set_synced_cb(on_time_synced_cb);
    } else {
        ESP_LOGW(TAG, RTC_NAME " not found — waiting for manual entry or NTP");
    }
    update_status_led();

    // wifi_manager_init altijd aanroepen — nodig zodat wifi_manager_start_ap()
    // later via de actionbutton (long press) gebruikt kan worden, ook in standalone modus.
    ESP_ERROR_CHECK(wifi_manager_init(wifi_event_cb));
    if (settings_get()->wifi_mode == 1) {
        ESP_ERROR_CHECK(wifi_manager_start());
    } else {
        ESP_LOGI(TAG, "WiFi-modus: standalone — geen automatische verbinding");
        s_wifi_skipped = true;
        update_status_led();
    }

    ESP_LOGI(TAG, "Initialization complete. Starting main loop.");

    while (true) {
        check_relay_schedule();
        vTaskDelay(pdMS_TO_TICKS(5 * 1000));
    }
}
