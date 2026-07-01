#include "pico_hid_ups.h"
#include "bsp/board_api.h"
#include "tusb.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "ws2812.pio.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>

// GP0: DRDN20-12 ALRM1 relay output (NO relay, high = alarm)
// GP1: DRDN20-12 ALRM2 relay output (NO relay, high = alarm)
// GP9: Mute button (active high, directly or via NO relay)
// GP10: Buzzer output (active high)
// GP16: WS2812 LED (onboard Waveshare RP2040-One)
static constexpr uint PIN_ALRM1 = 0;
static constexpr uint PIN_ALRM2 = 1;
static constexpr uint PIN_MUTE = 9;
static constexpr uint PIN_WS2812 = 16;
static constexpr uint PIN_BUZZER = 10;
static constexpr bool BUZZER_PASSIVE = false;
static constexpr float BUZZER_TONE_HZ = 4000.0f;

static AlarmControl buzzer_alarm_ctrl = AlarmControl::Enabled;
static uint32_t buzzer_cycle_start = 0;
static bool buzzer_active = false;
static bool buzzer_alarm_was_active = false;
static bool mute_btn_prev = false;
static uint buzzer_pwm_slice;
static uint buzzer_pwm_chan;
static uint16_t buzzer_pwm_half;

static PIO pio = pio0;
static uint sm = 0;

static void put_pixel(uint32_t grb) {
    pio_sm_put_blocking(pio, sm, grb << 8u);
}

static uint32_t urgb(uint8_t r, uint8_t g, uint8_t b) {
    return (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(b);
}

static void cdc_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void cdc_printf(const char *fmt, ...) {
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        tud_cdc_write(buf, static_cast<uint32_t>(n));
        tud_cdc_write_flush();
    }
}

static void buzzer_set_output(bool on) {
    if constexpr (BUZZER_PASSIVE) {
        pwm_set_chan_level(buzzer_pwm_slice, buzzer_pwm_chan, on ? buzzer_pwm_half : 0);
    } else {
        gpio_put(PIN_BUZZER, on);
    }
}

static void buzzer_task() {
    bool alrm1 = gpio_get(PIN_ALRM1);
    bool alrm2 = gpio_get(PIN_ALRM2);
    bool alarm_active = alrm1 || alrm2;

    if (!alarm_active && buzzer_alarm_was_active && buzzer_alarm_ctrl == AlarmControl::Muted) {
        buzzer_alarm_ctrl = AlarmControl::Enabled;
        hid_ups.set_audible_alarm_control(AlarmControl::Enabled);
        cdc_printf("[%lu] buzzer: muted->enabled (alarm cleared)\r\n", board_millis());
    }
    buzzer_alarm_was_active = alarm_active;

    bool mute_btn = gpio_get(PIN_MUTE);
    if (mute_btn && !mute_btn_prev && alarm_active && buzzer_alarm_ctrl == AlarmControl::Enabled) {
        buzzer_alarm_ctrl = AlarmControl::Muted;
        hid_ups.set_audible_alarm_control(AlarmControl::Muted);
        cdc_printf("[%lu] buzzer: mute button pressed\r\n", board_millis());
    }
    mute_btn_prev = mute_btn;

    bool should_buzz = alarm_active && buzzer_alarm_ctrl == AlarmControl::Enabled;

    if (should_buzz && !buzzer_active) {
        buzzer_cycle_start = board_millis();
    }
    buzzer_active = should_buzz;

    if (should_buzz) {
        // 15s cycle: 1s on, 1s off, 1s on, 1s off, 1s on, 10s off
        uint32_t t = (board_millis() - buzzer_cycle_start) % 15000;
        bool on = (t < 1000) || (t >= 2000 && t < 3000) || (t >= 4000 && t < 5000);
        buzzer_set_output(on);
    } else {
        buzzer_set_output(false);
    }
}

static void on_host_command(uint8_t report_id) {
    cdc_printf("[%lu] host SET_REPORT id=%u", board_millis(), report_id);
    if (report_id == 18) { // DelayBeforeShutdown
        cdc_printf(" delay_before_shutdown=%d", hid_ups.delay_before_shutdown());
        if (hid_ups.delay_before_shutdown() > 0)
            hid_ups.status.shutdown_imminent = 1;
    }
    if (report_id == 20) { // AudibleAlarmControl
        buzzer_alarm_ctrl = hid_ups.audible_alarm_control();
        bool alarm_active = gpio_get(PIN_ALRM1) || gpio_get(PIN_ALRM2);
        if (buzzer_alarm_ctrl == AlarmControl::Muted && !alarm_active) {
            buzzer_alarm_ctrl = AlarmControl::Enabled;
            hid_ups.set_audible_alarm_control(AlarmControl::Enabled);
        }
        const char *name = buzzer_alarm_ctrl == AlarmControl::Disabled ? "disabled"
                         : buzzer_alarm_ctrl == AlarmControl::Enabled  ? "enabled"
                                                                      : "muted";
        cdc_printf(" audible_alarm=%s", name);
    }
    cdc_printf("\r\n");
}

static void ups_task() {
    static uint32_t last_poll_ms = 0;
    static uint32_t last_send_ms = 0;
    static bool prev_alarm = false;
    uint32_t now = board_millis();

    if (now - last_poll_ms >= 100) {
        last_poll_ms = now;

        bool alrm1 = gpio_get(PIN_ALRM1);
        bool alrm2 = gpio_get(PIN_ALRM2);
        bool alarm_active = alrm1 || alrm2;

        if (alarm_active != prev_alarm) {
            prev_alarm = alarm_active;
            cdc_printf("[%lu] ALRM1=%u ALRM2=%u -> %s\r\n",
                       now, alrm1, alrm2,
                       alarm_active ? "ON BATTERY" : "AC OK");
        }

        if (!alarm_active) {
            hid_ups.status.ac_present = 1;
            hid_ups.status.charging = 0;
            hid_ups.status.discharging = 0;
            hid_ups.status.battery_present = 1;
            hid_ups.status.fully_charged = 1;
            hid_ups.status.fully_discharged = 0;
            hid_ups.status.below_remaining_capacity_limit = 0;
            hid_ups.set_remaining_capacity(100);
            hid_ups.set_runtime_to_empty(3600);
        } else {
            hid_ups.status.ac_present = 0;
            hid_ups.status.charging = 0;
            hid_ups.status.discharging = 1;
            hid_ups.status.battery_present = 1;
            hid_ups.status.fully_charged = 0;
            hid_ups.status.fully_discharged = 0;
            hid_ups.set_remaining_capacity(50);
            hid_ups.set_runtime_to_empty(300);
        }
    }

    if (now - last_send_ms >= 10000) {
        last_send_ms = now;
        hid_ups.send();
        cdc_printf("[%lu] status=0x%04X %s\r\n",
                   now,
                   static_cast<uint16_t>(hid_ups.status),
                   hid_ups.status.ac_present ? "OL" : "OB");
    }
}

static void led_task() {
    static uint32_t last_ms = 0;
    static bool blink_on = false;
    uint32_t now = board_millis();

    if (now - last_ms < 500) return;
    last_ms = now;

    if (!hid_ups.mounted()) {
        blink_on = !blink_on;
        put_pixel(blink_on ? urgb(0, 0, 32) : 0);
        return;
    }

    bool alrm1 = gpio_get(PIN_ALRM1);
    bool alrm2 = gpio_get(PIN_ALRM2);

    if ((alrm1 || alrm2) && buzzer_alarm_ctrl == AlarmControl::Muted) {
        put_pixel(urgb(32, 0, 32));
    } else if (alrm1 || alrm2) {
        put_pixel(urgb(32, 0, 0));
    } else {
        put_pixel(urgb(0, 32, 0));
    }
}

int main() {
    board_init();

    gpio_init(PIN_ALRM1);
    gpio_set_dir(PIN_ALRM1, GPIO_IN);
    gpio_pull_down(PIN_ALRM1);

    gpio_init(PIN_ALRM2);
    gpio_set_dir(PIN_ALRM2, GPIO_IN);
    gpio_pull_down(PIN_ALRM2);

    gpio_init(PIN_MUTE);
    gpio_set_dir(PIN_MUTE, GPIO_IN);
    gpio_pull_down(PIN_MUTE);

    uint offset = pio_add_program(pio, &ws2812_program);
    ws2812_program_init(pio, sm, offset, PIN_WS2812, 800000, false);

    if constexpr (BUZZER_PASSIVE) {
        gpio_set_function(PIN_BUZZER, GPIO_FUNC_PWM);
        buzzer_pwm_slice = pwm_gpio_to_slice_num(PIN_BUZZER);
        buzzer_pwm_chan = pwm_gpio_to_channel(PIN_BUZZER);
        uint32_t wrap = static_cast<uint32_t>(clock_get_hz(clk_sys) / BUZZER_TONE_HZ) - 1;
        pwm_set_wrap(buzzer_pwm_slice, static_cast<uint16_t>(wrap));
        buzzer_pwm_half = static_cast<uint16_t>((wrap + 1) / 2);
        pwm_set_chan_level(buzzer_pwm_slice, buzzer_pwm_chan, 0);
        pwm_set_enabled(buzzer_pwm_slice, true);
    } else {
        gpio_init(PIN_BUZZER);
        gpio_set_dir(PIN_BUZZER, GPIO_OUT);
        gpio_put(PIN_BUZZER, 0);
    }

    hid_ups.begin();
    hid_ups.on_set_report(on_host_command);

    tusb_init();

    while (true) {
        tud_task();
        ups_task();
        led_task();
        buzzer_task();
    }

    return 0;
}
