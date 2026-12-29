// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "display.h"
#include "hardware.h"
#include "settings.h"
#include "relay.h"

#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <string.h>
#include <time.h>

static const char *TAG    = "display";
static lv_disp_t  *s_disp = NULL;

/* ── Layout constants (afgeleid van logische dimensies) ────────────────────── */
#define BAR_H     (DISPLAY_LG_H / 8)
#define TL_ROW_Y   BAR_H
#define TL_ROW_H  ((DISPLAY_LG_H - BAR_H - DISPLAY_CORNER_R) / NUM_RELAYS)
#define TL_BAR_H  (TL_ROW_H * 7 / 10)
#define TL_BAR_Y  ((TL_ROW_H - TL_BAR_H) / 2)
#define DOT_SIZE  (TL_ROW_H * 3 / 5)
#define NAME_X    (2 + DOT_SIZE + 3)
#define NAME_W    (DISPLAY_LG_W / 3 - NAME_X)
#define TL_X      (NAME_X + NAME_W + 2)
#define TL_W      (DISPLAY_LG_W - TL_X - 2)

/* ── Colors ───────────────────────────────────────────────────────────────── */
#define COL_BG          lv_color_make( 10,  10,  30)
#define COL_BAR_BG      lv_color_make( 20,  20,  50)
#define COL_TL_BG       lv_color_make( 25,  25,  55)
#define COL_TL_ON       lv_color_make(  0, 160,  60)
#define COL_DOT_ON      lv_color_make(  0, 200,  80)
#define COL_DOT_OFF     lv_color_make(120,  30,  30)
#define COL_NOW_LINE    lv_color_make(255, 240,  50)
#define COL_NAME_TEXT   lv_color_make(190, 190, 190)
#define COL_STATUS_TEXT lv_color_make(220, 220, 220)
#define COL_DATE_TEXT   lv_color_make(160, 160, 180)

/* ── Home screen handles ──────────────────────────────────────────────────── */
static lv_obj_t          *s_home_scr   = NULL;
static lv_obj_t          *s_date_lbl   = NULL;
static lv_obj_t          *s_time_lbl   = NULL;
static lv_obj_t          *s_dot[NUM_RELAYS];
static lv_obj_t          *s_name_lbl[NUM_RELAYS];
static lv_obj_t          *s_tl_on[NUM_RELAYS];
static lv_obj_t          *s_tl_on2[NUM_RELAYS];
static lv_obj_t          *s_tl_now     = NULL;
static esp_timer_handle_t s_time_timer = NULL;

/* ── QR screen handles ────────────────────────────────────────────────────── */
static lv_obj_t *s_qr_scr  = NULL;
static lv_obj_t *s_prev_scr = NULL;

/* ── IP label handle ──────────────────────────────────────────────────────── */
static lv_obj_t *s_ip_lbl = NULL;

/* ── Dutch locale strings ─────────────────────────────────────────────────── */
static const char *DAY_NL[]   = {"zo","ma","di","wo","do","vr","za"};
static const char *MONTH_NL[] = {"jan","feb","mrt","apr","mei","jun",
                                  "jul","aug","sep","okt","nov","dec"};

/* ── Helpers ──────────────────────────────────────────────────────────────── */

static int min_to_x(int total_min)
{
    return TL_X + (int)((long)total_min * TL_W / 1440);
}

static void style_rect(lv_obj_t *obj, lv_color_t color)
{
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

/* ── Timer callback: update klok + tijdmarkering ─────────────────────────── */
static void time_timer_cb(void *arg)
{
    if (!s_home_scr || s_qr_scr) return;

    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);

    char date_buf[16], time_buf[10];
    snprintf(date_buf, sizeof(date_buf), "%s %02d %s",
             DAY_NL[t.tm_wday], t.tm_mday, MONTH_NL[t.tm_mon]);
    snprintf(time_buf, sizeof(time_buf), "%02d:%02d:%02d",
             t.tm_hour, t.tm_min, t.tm_sec);

    int now_x = min_to_x(t.tm_hour * 60 + t.tm_min);

    if (!lvgl_port_lock(50)) return;
    lv_label_set_text(s_date_lbl, date_buf);
    lv_label_set_text(s_time_lbl, time_buf);
    lv_obj_set_x(s_tl_now, now_x);
    lvgl_port_unlock();
}

/* ── display_init ─────────────────────────────────────────────────────────── */
void display_init(void)
{
    ledc_timer_config_t bl_timer = {
        .speed_mode      = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num       = LEDC_TIMER_0,
        .freq_hz         = 5000,
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&bl_timer));

    ledc_channel_config_t bl_channel = {
        .gpio_num   = DISPLAY_BLK_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel    = LEDC_CHANNEL_0,
        .timer_sel  = LEDC_TIMER_0,
        .duty       = 128,
        .hpoint     = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&bl_channel));

    spi_bus_config_t bus_cfg = {
        .sclk_io_num     = DISPLAY_SCLK_GPIO,
        .mosi_io_num     = DISPLAY_MOSI_GPIO,
        .miso_io_num     = -1,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = DISPLAY_BUFFER_SIZE * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num        = DISPLAY_DC_GPIO,
        .cs_gpio_num        = DISPLAY_CS_GPIO,
        .pclk_hz            = 20 * 1000 * 1000,
        .lcd_cmd_bits       = 8,
        .lcd_param_bits     = 8,
        .spi_mode           = 0,
        .trans_queue_depth  = DISPLAY_SPI_QUEUE,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io_handle));

    esp_lcd_panel_handle_t panel_handle = NULL;
    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = DISPLAY_RST_GPIO,
        .rgb_endian     = LCD_RGB_ENDIAN_RGB,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_cfg, &panel_handle));

    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel_handle, DISPLAY_X_GAP, DISPLAY_Y_GAP));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_handle, DISPLAY_INVERT_COLOR));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle     = io_handle,
        .panel_handle  = panel_handle,
        .color_format  = LV_COLOR_FORMAT_RGB565_SWAPPED,
        .buffer_size   = DISPLAY_BUFFER_SIZE,
        .double_buffer = DISPLAY_DOUBLE_BUFFER,
        .hres          = DISPLAY_LVGL_HRES,
        .vres          = DISPLAY_LVGL_VRES,
        .monochrome    = false,
        .rotation = {
            .swap_xy  = DISPLAY_SWAP_XY,
            .mirror_x = DISPLAY_MIRROR_X,
            .mirror_y = DISPLAY_MIRROR_Y,
        },
        .flags = {
            .buff_dma    = true,
            .buff_spiram = DISPLAY_BUFF_SPIRAM,
            .swap_bytes  = false,
        },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    if (!s_disp) {
        ESP_LOGE(TAG, "lvgl_port_add_disp mislukt");
        return;
    }

    if (DISPLAY_LV_ROTATION != LV_DISPLAY_ROTATION_0) {
        lv_display_set_rotation(s_disp, DISPLAY_LV_ROTATION);
    }

    ESP_LOGI(TAG, "Display geinitialiseerd (%dx%d)", DISPLAY_H_RES, DISPLAY_V_RES);
}

/* ── display_show_home ────────────────────────────────────────────────────── */
void display_show_home(void)
{
    lvgl_port_lock(0);

    s_home_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_home_scr, COL_BG, 0);
    lv_obj_set_style_bg_opa(s_home_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_home_scr, 0, 0);
    lv_obj_remove_flag(s_home_scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Statusbalk */
    lv_obj_t *bar = lv_obj_create(s_home_scr);
    lv_obj_set_size(bar, DISPLAY_LG_W, BAR_H);
    lv_obj_set_pos(bar, 0, 0);
    style_rect(bar, COL_BAR_BG);

    s_date_lbl = lv_label_create(bar);
    lv_obj_set_style_text_font(s_date_lbl, &DISPLAY_FONT, 0);
    lv_obj_set_style_text_color(s_date_lbl, COL_DATE_TEXT, 0);
    lv_obj_align(s_date_lbl, LV_ALIGN_LEFT_MID, DISPLAY_CORNER_R + 3, 0);
    lv_label_set_text(s_date_lbl, "-- -- ---");

    s_time_lbl = lv_label_create(bar);
    lv_obj_set_style_text_font(s_time_lbl, &DISPLAY_FONT, 0);
    lv_obj_set_style_text_color(s_time_lbl, COL_STATUS_TEXT, 0);
    lv_obj_align(s_time_lbl, LV_ALIGN_RIGHT_MID, -(DISPLAY_CORNER_R + 3), 0);
    lv_label_set_text(s_time_lbl, "--:--:--");

    s_ip_lbl = lv_label_create(bar);
    lv_obj_set_style_text_font(s_ip_lbl, &DISPLAY_FONT, 0);
    lv_obj_set_style_text_color(s_ip_lbl, COL_DATE_TEXT, 0);
    lv_obj_align(s_ip_lbl, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(s_ip_lbl, "");
    lv_obj_add_flag(s_ip_lbl, LV_OBJ_FLAG_HIDDEN);

    /* Relay rijen */
    for (int i = 0; i < NUM_RELAYS; i++) {
        int row_y = TL_ROW_Y + i * TL_ROW_H;

        /* Gekleurde stip (actuele staat) */
        s_dot[i] = lv_obj_create(s_home_scr);
        lv_obj_set_size(s_dot[i], DOT_SIZE, DOT_SIZE);
        lv_obj_set_pos(s_dot[i], 2, row_y + (TL_ROW_H - DOT_SIZE) / 2);
        lv_obj_set_style_bg_color(s_dot[i], COL_DOT_OFF, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_dot[i], 0, 0);
        lv_obj_set_style_pad_all(s_dot[i], 0, 0);
        lv_obj_set_style_radius(s_dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(s_dot[i], LV_OBJ_FLAG_SCROLLABLE);

        /* Relay naam (afgekapt) */
        s_name_lbl[i] = lv_label_create(s_home_scr);
        lv_obj_set_style_text_font(s_name_lbl[i], &DISPLAY_FONT, 0);
        lv_obj_set_style_text_color(s_name_lbl[i], COL_NAME_TEXT, 0);
        lv_obj_set_pos(s_name_lbl[i], NAME_X, row_y + (TL_ROW_H - DISPLAY_FONT_H) / 2);
        lv_obj_set_width(s_name_lbl[i], NAME_W);
        lv_label_set_long_mode(s_name_lbl[i], LV_LABEL_LONG_CLIP);
        lv_label_set_text(s_name_lbl[i], "...");

        /* Tijdlijn achtergrond (donkere balk voor 24h) */
        lv_obj_t *tl_bg = lv_obj_create(s_home_scr);
        lv_obj_set_size(tl_bg, TL_W, TL_BAR_H);
        lv_obj_set_pos(tl_bg, TL_X, row_y + TL_BAR_Y);
        style_rect(tl_bg, COL_TL_BG);

        /* ON-blok: normaal venster of 1e segment overnight */
        s_tl_on[i] = lv_obj_create(s_home_scr);
        style_rect(s_tl_on[i], COL_TL_ON);
        lv_obj_set_size(s_tl_on[i], 0, TL_BAR_H);
        lv_obj_set_pos(s_tl_on[i], TL_X, row_y + TL_BAR_Y);
        lv_obj_add_flag(s_tl_on[i], LV_OBJ_FLAG_HIDDEN);

        /* ON-blok 2: 2e segment voor overnight schema */
        s_tl_on2[i] = lv_obj_create(s_home_scr);
        style_rect(s_tl_on2[i], COL_TL_ON);
        lv_obj_set_size(s_tl_on2[i], 0, TL_BAR_H);
        lv_obj_set_pos(s_tl_on2[i], TL_X, row_y + TL_BAR_Y);
        lv_obj_add_flag(s_tl_on2[i], LV_OBJ_FLAG_HIDDEN);
    }

    /* Huidige-tijd markering: gele lijn over alle relay-rijen */
    s_tl_now = lv_obj_create(s_home_scr);
    lv_obj_set_size(s_tl_now, 2, NUM_RELAYS * TL_ROW_H);
    lv_obj_set_pos(s_tl_now, TL_X, TL_ROW_Y);
    style_rect(s_tl_now, COL_NOW_LINE);
    lv_obj_set_style_opa(s_tl_now, LV_OPA_70, 0);

    lv_scr_load(s_home_scr);
    lvgl_port_unlock();

    /* Start 1-seconde klok-timer */
    const esp_timer_create_args_t timer_args = {
        .callback = time_timer_cb,
        .name     = "disp_clock",
    };
    esp_timer_create(&timer_args, &s_time_timer);
    esp_timer_start_periodic(s_time_timer, 1000000);

    time_timer_cb(NULL);
    display_update_relay_states();
}

/* ── display_update_relay_states ──────────────────────────────────────────── */
void display_update_relay_states(void)
{
    if (!s_home_scr) return;

    const settings_t *cfg = settings_get();
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    int dow = (t.tm_wday + 6) % 7;  /* ma=0 … zo=6 */

    if (!lvgl_port_lock(50)) return;
    for (int i = 0; i < NUM_RELAYS; i++) {
        /* Stip: actuele hardware-staat */
        bool on = relay_get_state(i);
        lv_obj_set_style_bg_color(s_dot[i],
            on ? COL_DOT_ON : COL_DOT_OFF, 0);

        /* Naam (herlaad zodat settings-wijzigingen doorkomen) */
        lv_label_set_text(s_name_lbl[i],
            cfg->relay_names[i][0] ? cfg->relay_names[i] : "\xe2\x80\x94");

        /* Tijdlijn ON-blok(ken) */
        const day_schedule_t *day = &cfg->schedules[i].days[dow];
        lv_obj_add_flag(s_tl_on[i],  LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_tl_on2[i], LV_OBJ_FLAG_HIDDEN);

        if (day->enabled) {
            int on_m  = day->on_hour  * 60 + day->on_min;
            int off_m = day->off_hour * 60 + day->off_min;
            int row_y = TL_ROW_Y + i * TL_ROW_H;

            if (on_m < off_m) {
                /* Normaal dag-venster */
                int x1 = min_to_x(on_m);
                int x2 = min_to_x(off_m);
                lv_obj_set_pos(s_tl_on[i], x1, row_y + TL_BAR_Y);
                lv_obj_set_size(s_tl_on[i], x2 - x1, TL_BAR_H);
                lv_obj_remove_flag(s_tl_on[i], LV_OBJ_FLAG_HIDDEN);
            } else {
                /* Overnight: [on_m → middernacht] + [middernacht → off_m] */
                int x_on  = min_to_x(on_m);
                int x_off = min_to_x(off_m);
                lv_obj_set_pos(s_tl_on[i], x_on, row_y + TL_BAR_Y);
                lv_obj_set_size(s_tl_on[i], TL_X + TL_W - x_on, TL_BAR_H);
                lv_obj_remove_flag(s_tl_on[i], LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_pos(s_tl_on2[i], TL_X, row_y + TL_BAR_Y);
                lv_obj_set_size(s_tl_on2[i], x_off - TL_X, TL_BAR_H);
                lv_obj_remove_flag(s_tl_on2[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    lvgl_port_unlock();
}

/* ── QR scherm ────────────────────────────────────────────────────────────── */
void display_show_qr_ap(void)
{
    static const char QR_DATA[] = "WIFI:S:TimeSwitch-Setup;T:nopass;P:;;";

    static const lv_color_t COL_YELLOW = {.red = 255, .green = 215, .blue = 0};

    display_set_backlight(100);
    lvgl_port_lock(-1);

    s_prev_scr = lv_scr_act();

    s_qr_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_qr_scr, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(s_qr_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_qr_scr, 0, 0);

    lv_obj_t *title = lv_label_create(s_qr_scr);
    lv_label_set_text(title, "Scan QR om te verbinden");
    lv_obj_set_style_text_color(title, COL_YELLOW, 0);
    lv_obj_set_style_text_font(title, &DISPLAY_FONT, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, DISPLAY_CORNER_R + 3);

    lv_obj_t *qr = lv_qrcode_create(s_qr_scr);
    lv_qrcode_set_size(qr, DISPLAY_QR_SIZE);
    lv_qrcode_set_dark_color(qr, lv_color_make(0, 0, 0));
    lv_qrcode_set_light_color(qr, lv_color_make(255, 255, 255));
    lv_qrcode_update(qr, QR_DATA, strlen(QR_DATA));
    lv_obj_align(qr, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *ssid = lv_label_create(s_qr_scr);
    lv_label_set_text(ssid, "TimeSwitch-Setup");
    lv_obj_set_style_text_color(ssid, COL_YELLOW, 0);
    lv_obj_set_style_text_font(ssid, &DISPLAY_FONT, 0);
    lv_obj_align(ssid, LV_ALIGN_BOTTOM_MID, 0, -(DISPLAY_CORNER_R + 3));

    lv_scr_load(s_qr_scr);
    lvgl_port_unlock();
}

void display_show_qr_url(const char *url)
{
    static const lv_color_t COL_YELLOW = {.red = 255, .green = 215, .blue = 0};

    lvgl_port_lock(-1);

    s_prev_scr = lv_scr_act();

    s_qr_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_qr_scr, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(s_qr_scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_qr_scr, 0, 0);

    lv_obj_t *title = lv_label_create(s_qr_scr);
    lv_label_set_text(title, "Open in browser");
    lv_obj_set_style_text_color(title, COL_YELLOW, 0);
    lv_obj_set_style_text_font(title, &DISPLAY_FONT, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, DISPLAY_CORNER_R + 3);

    lv_obj_t *qr = lv_qrcode_create(s_qr_scr);
    lv_qrcode_set_size(qr, DISPLAY_QR_SIZE);
    lv_qrcode_set_dark_color(qr, lv_color_make(0, 0, 0));
    lv_qrcode_set_light_color(qr, lv_color_make(255, 255, 255));
    lv_qrcode_update(qr, url, strlen(url));
    lv_obj_align(qr, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *lbl = lv_label_create(s_qr_scr);
    lv_label_set_text(lbl, url);
    lv_obj_set_style_text_color(lbl, COL_YELLOW, 0);
    lv_obj_set_style_text_font(lbl, &DISPLAY_FONT, 0);
    lv_obj_align(lbl, LV_ALIGN_BOTTOM_MID, 0, -(DISPLAY_CORNER_R + 3));

    lv_scr_load(s_qr_scr);
    lvgl_port_unlock();
}

void display_hide_qr_ap(void)
{
    if (!s_qr_scr) return;

    lvgl_port_lock(-1);
    if (s_prev_scr) lv_scr_load(s_prev_scr);
    lv_obj_del(s_qr_scr);
    s_qr_scr   = NULL;
    s_prev_scr = NULL;
    lvgl_port_unlock();

    display_set_backlight(settings_get()->backlight_pct);
}

/* ── IP in statusbalk ────────────────────────────────────────────────────── */
void display_set_ip(const char *ip)
{
    if (!s_ip_lbl) return;
    if (!lvgl_port_lock(-1)) return;
    if (ip && ip[0]) {
        lv_label_set_text(s_ip_lbl, ip);
        lv_obj_remove_flag(s_ip_lbl, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_label_set_text(s_ip_lbl, "");
        lv_obj_add_flag(s_ip_lbl, LV_OBJ_FLAG_HIDDEN);
    }
    lvgl_port_unlock();
}

bool display_qr_is_showing(void)
{
    return s_qr_scr != NULL;
}

/* ── Herstart / factory-reset waarschuwingsscherm ─────────────────────────── */
static lv_obj_t *s_warn_scr = NULL;
static lv_obj_t *s_warn_lbl = NULL;

void display_show_restart_warning(bool factory_mode)
{
    lvgl_port_lock(-1);
    if (!s_warn_scr) {
        s_warn_scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(s_warn_scr, lv_color_make(140, 0, 0), 0);
        lv_obj_set_style_bg_opa(s_warn_scr, LV_OPA_COVER, 0);

        s_warn_lbl = lv_label_create(s_warn_scr);
        lv_obj_set_style_text_color(s_warn_lbl, lv_color_make(255, 255, 255), 0);
        lv_obj_set_style_text_font(s_warn_lbl, &DISPLAY_FONT, 0);
        lv_label_set_long_mode(s_warn_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(s_warn_lbl, DISPLAY_LG_W - 20);
        lv_obj_set_style_text_align(s_warn_lbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(s_warn_lbl, LV_ALIGN_CENTER, 0, 0);
    }
    lv_label_set_text(s_warn_lbl, factory_mode
        ? "Loslaten =\nFabrieksinstellingen\nherstellen"
        : "Loslaten =\nHerstart\n\nHoud vast (10s)\nvoor fabrieksinstellingen");
    lv_scr_load(s_warn_scr);
    lvgl_port_unlock();
}

void display_hide_restart_warning(void)
{
    if (!s_warn_scr) return;
    lvgl_port_lock(-1);
    if (s_home_scr) lv_scr_load(s_home_scr);
    lv_obj_del(s_warn_scr);
    s_warn_scr = NULL;
    s_warn_lbl = NULL;
    lvgl_port_unlock();
}

/* ── Backlight ────────────────────────────────────────────────────────────── */
void display_set_backlight(uint8_t pct)
{
    if (pct > 100) pct = 100;
    uint32_t duty = (pct * 255) / 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void display_next_page(void)
{
    ESP_LOGI(TAG, "display_next_page (geen extra pagina's)");
}
