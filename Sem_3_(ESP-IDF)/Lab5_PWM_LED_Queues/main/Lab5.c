#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/ledc.h"
#include "esp_log.h"

#define LED_PIN GPIO_NUM_23  // Светодиод на пине №23
#define TAG "LED_CONTROLLER"

// Константы для ШИМ
#define LEDC_TIMER              LEDC_TIMER_0
#define LEDC_MODE               LEDC_HIGH_SPEED_MODE
#define LEDC_CHANNEL            LEDC_CHANNEL_0
#define LEDC_DUTY_RES           LEDC_TIMER_13_BIT  // Разрешение 13 бит (0-8191)
#define LEDC_FREQUENCY          5000               // Частота ШИМ 5 кГц

// Перечисление состояний светодиода
typedef enum {
    STATE_ON,
    STATE_BLINK_50,
    STATE_BLINK_10,
    STATE_OFF,
    NUMBER_OF_STATE
} STATE;

// Длительности состояний (в миллисекундах)
static const unsigned int STATE_TIME[4] = {
    10 * 1000,  // STATE_ON (10 секунд)
    30 * 1000,  // STATE_BLINK_50 (30 секунд)
    30 * 1000,  // STATE_BLINK_10 (30 секунд)
    10 * 1000   // STATE_OFF (10 секунд)
};

// Структура для сообщений о состоянии диода
typedef struct {
    STATE stage;        // Текущая стадия
    int brightness;     // Скважность/яркость (0-100%)
    bool led_on;        // Состояние диода (true - включен, false - выключен)
    uint32_t timestamp; // Время изменения (в тиках)
} led_status_msg_t;

// Структура для управления яркостью
typedef struct {
    STATE new_state;
    int brightness;
} led_brightness_msg_t;

// Очереди
static QueueHandle_t brightness_queue = NULL;    // Для управления яркостью
static QueueHandle_t status_queue = NULL;        // Для отправки статуса

// Функция для преобразования тиков в секунды с округлением до десятых
static float get_rounded_seconds(uint32_t ticks) {
    // Конвертируем тики в миллисекунды (1 тик = 1 мс для ESP32 с частотой 1000 Гц)
    float seconds = (float)ticks / 100.0f;

    // Округляем до десятых (одного знака после запятой)
    return (float)((int)seconds);
}

// Задача 1: Управление состояниями светодиода
void state_manager_task(void *pvParameters) {

    led_brightness_msg_t brightness_msg;
    led_status_msg_t status_msg;
    status_msg.timestamp = xTaskGetTickCount();

    while (1) {
        // Перебираем состояния по кругу
        for (STATE state = STATE_ON; state < NUMBER_OF_STATE; state++) {
            TickType_t state_duration = pdMS_TO_TICKS(STATE_TIME[state]);
            TickType_t start_time = xTaskGetTickCount();

            switch (state) {
                case STATE_ON:
                    // Включено постоянно (100% яркость)
                    brightness_msg.new_state = STATE_ON;
                    brightness_msg.brightness = 100;
                    xQueueSend(brightness_queue, &brightness_msg, portMAX_DELAY);

                    // Отправляем сообщение о статусе
                    status_msg.stage = STATE_ON;
                    status_msg.brightness = 100;
                    status_msg.led_on = true;
                    status_msg.timestamp = xTaskGetTickCount();
                    xQueueSend(status_queue, &status_msg, portMAX_DELAY);

                    vTaskDelay(state_duration);
                    break;

                case STATE_BLINK_50:
                    // Моргание 50% (5 сек включено, 5 сек выключено)
                    while ((xTaskGetTickCount() - start_time) < state_duration) {
                        static bool blink_toggle_50 = true;

                        brightness_msg.new_state = STATE_BLINK_50;
                        if (blink_toggle_50) {
                            brightness_msg.brightness = 100;  // Включено
                        } else {
                            brightness_msg.brightness = 0;    // Выключено
                        }
                        xQueueSend(brightness_queue, &brightness_msg, portMAX_DELAY);

                        // Отправляем сообщение о статусе
                        status_msg.stage = STATE_BLINK_50;
                        status_msg.brightness = blink_toggle_50 ? 100 : 0;
                        status_msg.led_on = blink_toggle_50;
                        status_msg.timestamp = xTaskGetTickCount();
                        xQueueSend(status_queue, &status_msg, portMAX_DELAY);

                        blink_toggle_50 = !blink_toggle_50;
                        vTaskDelay(pdMS_TO_TICKS(5000));  // 5 секунд

                        // Проверяем не истекло ли время состояния
                        if ((xTaskGetTickCount() - start_time) >= state_duration) {
                            break;
                        }
                    }
                    break;

                case STATE_BLINK_10:
                    // Моргание 10% (1 сек включено, 9 сек выключено)
                    while ((xTaskGetTickCount() - start_time) < state_duration) {
                        brightness_msg.new_state = STATE_BLINK_10;
                        brightness_msg.brightness = 100;  // Включено
                        xQueueSend(brightness_queue, &brightness_msg, portMAX_DELAY);

                        // Отправляем сообщение о статусе (включение)
                        status_msg.stage = STATE_BLINK_10;
                        status_msg.brightness = 100;
                        status_msg.led_on = true;
                        status_msg.timestamp = xTaskGetTickCount();
                        xQueueSend(status_queue, &status_msg, portMAX_DELAY);

                        vTaskDelay(pdMS_TO_TICKS(1000));  // 1 секунда включено

                        brightness_msg.new_state = STATE_BLINK_10;
                        brightness_msg.brightness = 0;    // Выключено
                        xQueueSend(brightness_queue, &brightness_msg, portMAX_DELAY);

                        // Отправляем сообщение о статусе (выключение)
                        status_msg.stage = STATE_BLINK_10;
                        status_msg.brightness = 0;
                        status_msg.led_on = false;
                        status_msg.timestamp = xTaskGetTickCount();
                        xQueueSend(status_queue, &status_msg, portMAX_DELAY);

                        vTaskDelay(pdMS_TO_TICKS(9000));  // 9 секунд выключено

                        // Проверяем не истекло ли время состояния
                        if ((xTaskGetTickCount() - start_time) >= state_duration) {
                            break;
                        }
                    }
                    break;

                case STATE_OFF:
                    // Выключено постоянно (0% яркость)
                    brightness_msg.new_state = STATE_OFF;
                    brightness_msg.brightness = 0;
                    xQueueSend(brightness_queue, &brightness_msg, portMAX_DELAY);

                    // Отправляем сообщение о статусе
                    status_msg.stage = STATE_OFF;
                    status_msg.brightness = 0;
                    status_msg.led_on = false;
                    status_msg.timestamp = xTaskGetTickCount();
                    xQueueSend(status_queue, &status_msg, portMAX_DELAY);

                    vTaskDelay(state_duration);
                    break;

                default:
                    break;
            }
        }
    }
}

// Задача 2: Управление светодиодом с помощью ШИМ (мигание)
void led_blink_task(void *pvParameters) {

    // Конфигурация таймера ШИМ
    ledc_timer_config_t ledc_timer = {
        .speed_mode       = LEDC_MODE,
        .timer_num        = LEDC_TIMER,
        .duty_resolution  = LEDC_DUTY_RES,
        .freq_hz          = LEDC_FREQUENCY,
        .clk_cfg          = LEDC_AUTO_CLK
    };
    ledc_timer_config(&ledc_timer);

    // Конфигурация канала ШИМ
    ledc_channel_config_t ledc_channel = {
        .speed_mode     = LEDC_MODE,
        .channel        = LEDC_CHANNEL,
        .timer_sel      = LEDC_TIMER,
        .intr_type      = LEDC_INTR_DISABLE,
        .gpio_num       = LED_PIN,
        .duty           = 0,
        .hpoint         = 0
    };
    ledc_channel_config(&ledc_channel);

    led_brightness_msg_t brightness_msg;

    while (1) {
        // Ждем сообщение об изменении яркости
        if (xQueueReceive(brightness_queue, &brightness_msg, portMAX_DELAY) == pdTRUE) {
            // Обновляем яркость светодиода
            uint32_t duty = (8191 * brightness_msg.brightness) / 100;

            ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, duty);
            ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
        }
    }
}

// Задача 3: Сбор сообщений о состоянии диода с табличным выводом
void status_collector_task(void *pvParameters) {

    led_status_msg_t status_msg;
    uint32_t message_count = 0;

    // Выводим заголовок таблицы при первом запуске
    ESP_LOGI(TAG, "\t====================================================");
    ESP_LOGI(TAG, "\t| # |   Time   |    Stage    | Brightness | Status |");
    ESP_LOGI(TAG, "\t====================================================");

    while (1) {
        // Ждем сообщение о состоянии диода
        if (xQueueReceive(status_queue, &status_msg, portMAX_DELAY) == pdTRUE) {
            message_count++;

            // Получаем время с округлением до десятых секунд
            float time_sec = get_rounded_seconds(status_msg.timestamp);

            // Форматируем строку времени (до 1 знака после запятой)
            char time_str[10];
            snprintf(time_str, sizeof(time_str), "%5.1fs", time_sec);

            // Укорачиваем название состояния для лучшего отображения
            const char* stage_name;
            switch(status_msg.stage) {
                case STATE_ON:      stage_name = "ON      "; break;
                case STATE_BLINK_50: stage_name = "BLINK_50"; break;
                case STATE_BLINK_10: stage_name = "BLINK_10"; break;
                case STATE_OFF:     stage_name = "OFF     "; break;
                default:            stage_name = "UNKNOWN "; break;
            }

            // Выводим строку таблицы с выравниванием и табуляцией в начале
            ESP_LOGI(TAG, "\t|%3lu| %9s | %10s |    %3d%%    |  %3s   |",
                    message_count,
                    time_str,
                    stage_name,
                    status_msg.brightness,
                    status_msg.led_on ? "ON" : "OFF");

            // Каждые 10 сообщений выводим разделительную линию
            if (message_count % 10 == 0) {
                ESP_LOGI(TAG, "\t|--------------------------------------------------|");
            }
        }
    }
}

void app_main(void) {
    // Инициализация логгера
    esp_log_level_set(TAG, ESP_LOG_INFO);

    // Создаем очереди
    brightness_queue = xQueueCreate(5, sizeof(led_brightness_msg_t));
    status_queue = xQueueCreate(10, sizeof(led_status_msg_t));

    if (brightness_queue == NULL || status_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create queues");
        return;
    }

    // Создаем задачи в нужном порядке приоритетов
    xTaskCreate(state_manager_task,    "State Manager",    4096, NULL, 3, NULL);
    vTaskDelay(pdMS_TO_TICKS(100));  // Небольшая задержка для инициализации
    xTaskCreate(led_blink_task,       "LED Blink Task",   4096, NULL, 2, NULL);
    vTaskDelay(pdMS_TO_TICKS(100));  // Небольшая задержка для инициализации
    xTaskCreate(status_collector_task, "Status Collector", 4096, NULL, 1, NULL);

    // Главная задача завершается
    vTaskDelete(NULL);
}