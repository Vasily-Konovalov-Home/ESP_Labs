#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_log.h"

#define LED_PIN GPIO_NUM_23      // Диод на пине №23
#define BUTTON_PIN GPIO_NUM_0    // Кнопка BOOT для пробуждения/включения
#define TAG "LED_SLEEP_CONTROLLER"

// Перечисление состояний
typedef enum {
    STATE_ON,
    STATE_BLINK_50,
    STATE_BLINK_10,
    STATE_OFF,
    NUMBER_OF_STATE
} STATE;

// Массив таймера состояний
static const unsigned int STATE_TIME[4] = {
    10 * 1000,   // STATE_ON - 5 секунд
    2 * 60 * 1000,  // STATE_BLINK_50 - 10 секунд
    1 * 60 * 1000,  // STATE_BLINK_10 - 10 секунд
    10 * 1000    // STATE_OFF - 5 секунд
};

// Массив для таймера скважности
static const unsigned int BLINK_TIME[3] = {
    5000,  // 500 мс (50% скважности)
    1000,  // 200 мс (10% скважности - горит)
    9000  // 1800 мс (10% скважности - не горит)
};

// Глобальные переменные
static STATE current_state = STATE_OFF;
static TimerHandle_t state_timer;
static TimerHandle_t blink_timer;
static bool LED_STATE;
static RTC_DATA_ATTR unsigned int boot_count = -1;
static RTC_DATA_ATTR STATE saved_state = STATE_OFF;  // Сохраняем состояние между снами
static bool going_to_sleep = false;  // Флаг перехода в сон

// Прототипы функций
void callBlinkTimer(TimerHandle_t xTimer);
void callStateTimer(TimerHandle_t xTimer);
void initStateTimer(void);
void initBlinkTimer(void);
void stateUpdate(void);
void prepareForDeepSleep(void);
void button_task(void *arg);

// Инициализация таймера состояний
void initStateTimer(void) {
    if (state_timer != NULL) {
        xTimerDelete(state_timer, 0);
    }

    state_timer = xTimerCreate(
        "State Timer",
        pdMS_TO_TICKS(STATE_TIME[current_state]),
        pdFALSE,
        (void*)0,
        callStateTimer
    );

    if (state_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create state timer");
        return;
    }

    xTimerStart(state_timer, 0);
}

// Инициализация таймера мерцания
void initBlinkTimer(void) {
    if (blink_timer != NULL) {
        xTimerDelete(blink_timer, 0);
    }

    blink_timer = xTimerCreate(
        "Blink Timer",
        pdMS_TO_TICKS(BLINK_TIME[0]),
        pdFALSE,
        (void*)1,
        callBlinkTimer
    );

    if (blink_timer == NULL) {
        ESP_LOGE(TAG, "Failed to create blink timer");
        return;
    }
}

// Коллбек для таймера мерцания
void callBlinkTimer(TimerHandle_t xTimer) {
    LED_STATE = !LED_STATE;
    gpio_set_level(LED_PIN, LED_STATE);

    if (current_state == STATE_BLINK_50) {
        if (LED_STATE) {
            xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0);
            ESP_LOGI(TAG, "LED_ON (50%%)");
        } else {
            xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0);
            ESP_LOGI(TAG, "LED_OFF (50%%)");
        }
    } else if (current_state == STATE_BLINK_10) {
        if (LED_STATE) {
            xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0);
            ESP_LOGI(TAG, "LED_ON (10%%)");
        } else {
            xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[2]), 0);
            ESP_LOGI(TAG, "LED_OFF (10%%)");
        }
    }
}

// Коллбек для таймера состояния
void callStateTimer(TimerHandle_t xTimer) {
    if (!going_to_sleep) {
        stateUpdate();
        // Обновляем период таймера для нового состояния
        xTimerChangePeriod(state_timer, pdMS_TO_TICKS(STATE_TIME[current_state]), 0);
    }
}

// Подготовка к глубокому сну
void prepareForDeepSleep(void) {
    going_to_sleep = true;

    ESP_LOGI(TAG, "Preparing for deep sleep...");

    // 1. Останавливаем таймеры
    if (state_timer != NULL) {
        xTimerStop(state_timer, 0);
    }
    if (blink_timer != NULL) {
        xTimerStop(blink_timer, 0);
    }

    // 2. Выключаем светодиод
    gpio_set_level(LED_PIN, 0);

    // 3. Мигаем 3 раза перед сном (визуальный индикатор)
    for (int i = 0; i < 3; i++) {
        gpio_set_level(LED_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level(LED_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    // 4. Сохраняем текущее состояние
    saved_state = current_state;
    ESP_LOGI(TAG, "Saved state: %d", saved_state);

    // 5. Настраиваем пробуждение
    // Пробуждение по таймеру (через 10 секунд)
    esp_sleep_enable_timer_wakeup(10 * 1000000); // 10 секунд

    // И пробуждение по кнопке (GPIO0)
    // Используем EXT0 для низкого уровня (кнопка нажата = LOW)
    esp_sleep_enable_ext0_wakeup(BUTTON_PIN, 0); // 0 = LOW уровень

    // 6. Небольшая задержка для завершения логов
    vTaskDelay(pdMS_TO_TICKS(100));

    ESP_LOGI(TAG, "Entering deep sleep...");
    ESP_LOGI(TAG, "Wake up in 10 seconds or press BOOT button");

    // 7. Флаш логов
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(100));

    // 8. Переход в глубокий сон
    esp_deep_sleep_start();
}

// Функция изменения состояния
void stateUpdate(void) {
    // Переходим к следующему состоянию
    current_state = (STATE)((current_state + 1) % NUMBER_OF_STATE);

    ESP_LOGI(TAG, "Switching to state: %d", current_state);

    switch (current_state) {
        case STATE_ON:
            LED_STATE = true;
            gpio_set_level(LED_PIN, LED_STATE);
            ESP_LOGI(TAG, "STATE_ON - LED ON");
            break;

        case STATE_BLINK_50:
            LED_STATE = false;
            gpio_set_level(LED_PIN, LED_STATE);
            if (blink_timer != NULL) {
                xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0);
                xTimerStart(blink_timer, 0);
            }
            ESP_LOGI(TAG, "STATE_BLINK_50%%");
            break;

        case STATE_BLINK_10:
            LED_STATE = false;
            gpio_set_level(LED_PIN, LED_STATE);
            if (blink_timer != NULL) {
                xTimerStop(blink_timer, 0);
                xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0);
                xTimerStart(blink_timer, 0);
            }
            ESP_LOGI(TAG, "STATE_BLINK_10%%");
            break;

        case STATE_OFF:
            if (blink_timer != NULL) {
                xTimerStop(blink_timer, 0);
            }
            LED_STATE = false;
            gpio_set_level(LED_PIN, LED_STATE);
            ESP_LOGI(TAG, "STATE_OFF - LED OFF");

            // После STATE_OFF сразу идем в сон
            // Небольшая задержка перед сном
            vTaskDelay(pdMS_TO_TICKS(1000));
            prepareForDeepSleep();
            break;
        default: ;
    }
}

// Задача для обработки кнопки
void button_task(void *arg) {
    bool button_state = true;  // Кнопка не нажата (подтянута к VCC)
    bool last_button_state = true;
    uint32_t button_press_time = 0;

    while (1) {
        // Читаем состояние кнопки
        button_state = gpio_get_level(BUTTON_PIN);

        // Обнаружение нажатия (HIGH -> LOW)
        if (last_button_state == true && button_state == false) {
            button_press_time = xTaskGetTickCount();
            ESP_LOGI(TAG, "Button pressed");
        }

        // Обнаружение отпускания (LOW -> HIGH)
        if (last_button_state == false && button_state == true) {
            uint32_t press_duration = xTaskGetTickCount() - button_press_time;

            if (press_duration > pdMS_TO_TICKS(3000)) {
                // Долгое нажатие (3 секунды) - принудительный переход в сон
                ESP_LOGI(TAG, "Long press detected - going to sleep");
                prepareForDeepSleep();
            } else if (press_duration > pdMS_TO_TICKS(50)) {
                // Короткое нажатие - перезапуск цикла
                ESP_LOGI(TAG, "Short press - restarting cycle");

                // Останавливаем текущий цикл и начинаем с STATE_ON
                if (state_timer != NULL) {
                    xTimerStop(state_timer, 0);
                }
                current_state = STATE_OFF;
                stateUpdate();
                initStateTimer();
            }
        }

        last_button_state = button_state;
        vTaskDelay(pdMS_TO_TICKS(50));  // Проверяем каждые 50 мс
    }
}

void app_main(void) {
    // Инициализация логгера
    esp_log_level_set(TAG, ESP_LOG_INFO);

    // Увеличиваем счетчик загрузок
    boot_count++;
    ESP_LOGI(TAG, "Boot count: %d", boot_count);

    // Проверяем причину пробуждения
    esp_sleep_wakeup_cause_t wakeup_reason = esp_sleep_get_wakeup_cause();

    switch (wakeup_reason) {
        case ESP_SLEEP_WAKEUP_TIMER:
            ESP_LOGI(TAG, "Woke up from timer");
            // После пробуждения по таймеру продолжаем с сохраненного состояния
            current_state = saved_state - ((saved_state!=STATE_OFF) ? STATE_BLINK_50 : STATE_ON);
            break;

        case ESP_SLEEP_WAKEUP_EXT0:
            ESP_LOGI(TAG, "Woke up from button press");
            // После пробуждения по кнопке начинаем с сохраненного состояния
            current_state = saved_state - ((saved_state!=STATE_OFF) ? STATE_BLINK_50 : STATE_ON);
            break;

        default:
            ESP_LOGI(TAG, "Normal boot or reset");
            current_state = STATE_OFF;  // Начинаем с первого состояния
            break;
    }




    initBlinkTimer();
    // Инициализируем первое состояние
    stateUpdate();

    // Инициализация GPIO для светодиода
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << LED_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);

    // Инициализация GPIO для кнопки
    gpio_config_t button_conf = {
        .pin_bit_mask = (1ULL << BUTTON_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,    // Внутренняя подтяжка к VCC
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE       // Без прерываний, будем опрашивать
    };
    gpio_config(&button_conf);

    ESP_LOGI(TAG, "System started. Starting with state: %d", saved_state);
    ESP_LOGI(TAG, "Press BOOT button to restart cycle");
    ESP_LOGI(TAG, "Hold BOOT button for 3 seconds to force sleep");

    initStateTimer();

    if (state_timer == NULL || blink_timer == NULL) {
        ESP_LOGE(TAG, "Timer creation failed");
        return;
    }

    // Создаем задачу для обработки кнопки
    xTaskCreate(button_task, "button_task", 2048, NULL, 5, NULL);

    // Основной цикл
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}