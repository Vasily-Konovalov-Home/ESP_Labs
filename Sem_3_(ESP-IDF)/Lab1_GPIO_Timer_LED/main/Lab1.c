#include "driver/gpio.h"
#include "driver/timer.h"

#define EXT_LED_PIN GPIO_NUM_23

typedef struct {
    int duration_ms;
    int state;
} led_step_t;

static led_step_t ext_steps[] = {
    {1000, 1},
    {1000, 0},
    {5000, 1},
    {1000, 0},
    {2000, 1}
};

static unsigned int current_step = 0;
static timer_group_t TIMER_GROUP = TIMER_GROUP_0;
static timer_idx_t TIMER_NUM = TIMER_0;

static void IRAM_ATTR timer_isr(void* arg) {
    timer_group_clr_intr_status_in_isr(TIMER_GROUP, TIMER_NUM);
    gpio_set_level(EXT_LED_PIN, ext_steps[current_step].state);

    timer_set_counter_value(TIMER_GROUP, TIMER_NUM, 0);
    timer_set_alarm_value(TIMER_GROUP, TIMER_NUM, ext_steps[current_step].duration_ms * 1000);
    timer_group_enable_alarm_in_isr(TIMER_GROUP, TIMER_NUM);

    current_step = (current_step + 1) % (sizeof(ext_steps)/sizeof(ext_steps[0]));
}

void app_main(void) {
    gpio_reset_pin(EXT_LED_PIN);
    gpio_set_direction(EXT_LED_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(EXT_LED_PIN, 0);

    timer_config_t config = {
        .divider = 80,
        .counter_dir = TIMER_COUNT_UP,
        .counter_en = TIMER_PAUSE,
        .alarm_en = TIMER_ALARM_EN,
        .auto_reload = false,
    };

    timer_init(TIMER_GROUP, TIMER_NUM, &config);
    timer_isr_register(TIMER_GROUP, TIMER_NUM, timer_isr, NULL, ESP_INTR_FLAG_IRAM, NULL);

    gpio_set_level(EXT_LED_PIN, ext_steps[current_step].state);
    timer_set_counter_value(TIMER_GROUP, TIMER_NUM, 0);
    timer_set_alarm_value(TIMER_GROUP, TIMER_NUM, ext_steps[current_step].duration_ms * 1000);
    timer_start(TIMER_GROUP, TIMER_NUM);
}