#include "sdkconfig.h"

// Стандартные библиотеки C
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

// FreeRTOS для многозадачности
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ESP32 системные библиотеки
#include "esp_log.h"
#include "esp_err.h"
#include "nvs_flash.h"

// Драйверы периферии
#include "driver/gpio.h"
#include "driver/timer.h"

// BLE библиотеки
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_gatt_common_api.h"

static void init_ble(void);
static void init_led_timer(void);
static void init_battery_timer(void);
static void battery_update_task(void *arg);
static void cycle_update_task(void *arg);
static void gap_event_handler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param);
static void gatts_event_handler(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if,
                               esp_ble_gatts_cb_param_t *param);


static const char *TAG = "ESP32 Lab2";

//  Пины и таймеры
#define LED_PIN             GPIO_NUM_23
#define LED_TIMER_GROUP     TIMER_GROUP_0
#define LED_TIMER_NUM       TIMER_0
#define BATT_TIMER_GROUP    TIMER_GROUP_0
#define BATT_TIMER_NUM      TIMER_1

//  UUID сервисов и характеристик
#define UUID_CUSTOM_CYCLE_SERVICE           0xFFF0
#define UUID_CUSTOM_CYCLE_CHARACTERISTIC    0xFFF1
#define UUID_BATTERY_SERVICE                0x180F
#define UUID_BATTERY_CHARACTERISTIC         0x2A19

//  Другие константы
#define GATTS_APP_ID    0x01
#define DEVICE_NAME     "ESP32 BLE Lab2"
#define BATTERY_UPDATE_MS 10000

//  NVS namespace и ключ для цикла
#define NVS_NS "lab3"
#define NVS_KEY_CYCLES "cycle_count"

//  Структура для стадии мигания
typedef struct {
    int duration_ms;
    int led_state;
} led_step_t;

static led_step_t led_state[] ={
    {1000, 1},
    {1000, 0},
    {5000, 1},
    {1000, 0},
    {2000, 1}
};

//  Глобальные переменные
static volatile int current_step = 0;
static volatile uint32_t cycle_counter = 0;
static volatile uint8_t battery_level = 100;

//  Дескрипторы для конфигурации характеристик
//  Позволяем включать/выключать уведомления
static uint8_t cycle_cccd[2] = {0, 0};
static uint8_t battery_cccd[2] = {0, 0};

//  Отпровляемые значения
static uint32_t cycle_value = 0;
static uint8_t battery_value = 100;

// UUID стандартных дескрипторов BLE
static const uint16_t PRIMARY_SERVICE_UUID   = ESP_GATT_UUID_PRI_SERVICE;
static const uint16_t CHARACTERISTIC_UUID    = ESP_GATT_UUID_CHAR_DECLARE;
static const uint16_t CCCD_UUID              = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;

// Флаги свойств характеристики: чтение + уведомления
static const uint8_t CHAR_PROP_READ_NOTIFY =
    ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_NOTIFY;

//  ===================================================================================================================

//  Индексы в таблице атрибутов для сервиса циклов
enum {
    CYC_SVC_IDX,        // Сам сервис
    CYC_CHAR_IDX,       // Объявление характеристики
    CYC_VAL_IDX,        // Значение характеристики
    CYC_CCCD_IDX,       // CCCD дескриптор
    CYC_IDX_COUNT       // Общее количество (для инициализации массива)
};

//  Массив для хранения указателей на атрибуты
static uint16_t cycle_handle[CYC_IDX_COUNT];

// UUID наших кастомных сервиса и характеристики
static const uint16_t cycle_service_uuid = UUID_CUSTOM_CYCLE_SERVICE;
static const uint16_t cycle_characteristic_uuid = UUID_CUSTOM_CYCLE_CHARACTERISTIC;

//  Таблица атрибутов сервиса
static const esp_gatts_attr_db_t cycle_gatt_db[CYC_IDX_COUNT] = {
    //  Объявление сервиса
    [CYC_SVC_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},      // Автоматически отвечать на запросы
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,                 // UUID 16-битный (2 байта)
            .uuid_p = (uint8_t *)&PRIMARY_SERVICE_UUID,     // UUID типа "Primary Service"
            .perm = ESP_GATT_PERM_READ,                     // Разрешение: только чтение
            .max_length = sizeof(uint16_t),                 // Максимальный размер: 2 байта (для UUID сервиса)
            .length = sizeof(uint16_t),                     // Фактический размер: 2 байта
            .value = (uint8_t *)&cycle_service_uuid         // Значение: UUID нашего сервиса (0xFFF0)
        }
    },

    //  Объявление характеристик
    [CYC_CHAR_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&CHARACTERISTIC_UUID,      // UUID типа "Characteristic"
            .perm = ESP_GATT_PERM_READ,                     // Разрешение: только чтение
            .max_length = sizeof(uint8_t),                  // Макс. размер: 1 байт (для свойств)
            .length = sizeof(uint8_t),                      // Факт. размер: 1 байт
            // Значение: свойства характеристики (1 байт с флагами)
            .value = (uint8_t *)&CHAR_PROP_READ_NOTIFY      // Читать можно всегда, уведомления - если клиент включит их через CCCD
        }
    },

    //  Атрибут значения характеристики
    [CYC_VAL_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&cycle_characteristic_uuid,  // UUID нашей характеристики (0xFFF1)
            .perm = ESP_GATT_PERM_READ,      // Разрешение: только чтение
            .max_length = sizeof(uint32_t),  // Макс. размер: 4 байта (32-битный счетчик)
            .length = sizeof(uint32_t),      // Факт. размер: 4 байта
            // Значение: начальное значение счетчика циклов
            .value = (uint8_t *)&cycle_value  // Указатель на переменную cycle_value
        }
    },

    //  Атрибут дескриптора для управления уведомлениями
    [CYC_CCCD_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&CCCD_UUID,                    // UUID типа CCCD
            .perm = ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,   // Чтение и запись
            // Клиент может читать текущее состояние и писать новые значения
            .max_length = sizeof(uint16_t),                     // Макс. размер: 2 байта
            .length = sizeof(uint16_t),                         // Факт. размер: 2 байта
            // Значение: начальное состояние CCCD (0x0000 = уведомления выключены)
            .value = cycle_cccd                                 // Указатель на массив из 2 байт
            // 0x0000 = уведомления выключены
            // 0x0001 = уведомления включены
        }
    }
};

//  ===================================================================================================================

//  Индексы в таблице атрибутов для сервиса циклов
enum {
    BATT_SVC_IDX,        // Сам сервис
    BATT_CHAR_IDX,       // Объявление характеристики
    BATT_VAL_IDX,        // Значение характеристики
    BATT_CCCD_IDX,       // CCCD дескриптор
    BATT_IDX_COUNT       // Общее количество (для инициализации массива)
};

//  Массив для хранения указателей на атрибуты
static uint16_t battery_handle[BATT_IDX_COUNT];

// UUID сервиса и характеристики батареи
static const uint16_t battery_service_uuid = UUID_BATTERY_SERVICE;
static const uint16_t battery_characteristic_uuid = UUID_BATTERY_CHARACTERISTIC;

static const esp_gatts_attr_db_t battery_gatt_db[BATT_IDX_COUNT] = {
    // Атребут сервиса батареи
    [BATT_SVC_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&PRIMARY_SERVICE_UUID,
            .perm = ESP_GATT_PERM_READ,
            .max_length = sizeof(uint16_t),
            .length = sizeof(uint16_t),
            .value = (uint8_t *)&battery_service_uuid
        }
    },

    // Атрибут объявления характеристик
    [BATT_CHAR_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&CHARACTERISTIC_UUID,
            .perm = ESP_GATT_PERM_READ,
            .max_length = sizeof(uint8_t),
            .length = sizeof(uint8_t),
            .value = (uint8_t *)&CHAR_PROP_READ_NOTIFY
        }
    },

    // Атрибут значения уровня батареи
    [BATT_VAL_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&battery_characteristic_uuid,
            .perm = ESP_GATT_PERM_READ,
            .max_length = sizeof(uint8_t),
            .length = sizeof(uint8_t),
            .value = (uint8_t *)&battery_value
        }
    },

    //  Атрибут дескриптора для управления уведомлениями
    [BATT_CCCD_IDX] = {
        .attr_control = {ESP_GATT_AUTO_RSP},
        .att_desc = {
            .uuid_length = ESP_UUID_LEN_16,
            .uuid_p = (uint8_t *)&CCCD_UUID,
            .perm = ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
            .max_length = sizeof(uint16_t),
            .length = sizeof(uint16_t),
            .value = battery_cccd
        }
    }
};

//  ===================================================================================================================

//  GATT интерфейс
static esp_gatt_if_t gatts_interface = ESP_GATT_IF_NONE;

//  ID подключения
static uint16_t connection_id = 0xFFFF;

//  Флаг подключения
static bool is_connected = false;

//  Флаги активности сервисов
static bool cycle_service_active = false;
static bool battery_service_active = false;

// Хендлы на таски
static TaskHandle_t battery_task_handle = NULL;
static TaskHandle_t cycle_task_handle = NULL;

// =============================================================================
// ФУНКЦИИ ДЛЯ РАБОТЫ С ЭНЕРГОНЕЗАВИСИМОЙ ПАМЯТЬЮ (NVS)
// =============================================================================

// Функция ЗАГРУЗКИ значения счётчика циклов из NVS (Вызываем один раз)
static void nvs_load_cycles(void) {
    nvs_handle_t h;  // Дескриптор к области NVS_NS "lab3"

    //    1. Открываем "lab3" в режиме чтения
    //    NVS_READONLY = можем только читать, но не менять
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);

    // Если не удалось открыть
    if (err != ESP_OK) {
        cycle_counter = 0;  // Ставим счётчик в 0
        ESP_LOGI(TAG, "NVS: Пространство '%s' не найдено, начинаем с 0", NVS_NS);
        return;
    }

    // 2. считываем значение с "cycle_count"
    uint32_t saved_value = 0;
    err = nvs_get_u32(h, NVS_KEY_CYCLES, &saved_value);

    // 3. Закрываем NVS
    nvs_close(h);

    // 4. проверяем результат чтения
    if (err == ESP_OK) {
        cycle_counter = saved_value;  // Восстанавливаем счётчик
        ESP_LOGI(TAG, "NVS: Загружено сохраненное значение циклов: %lu",
                (unsigned long)saved_value);
    } else {
        cycle_counter = 0;  // Начинаем с 0
        ESP_LOGI(TAG, "NVS: Значение '%s' не найдено, начинаем с 0", NVS_KEY_CYCLES);
    }
}

// Функция сохранения значения счётчика циклов в NVS
// Вызывается каждый раз, когда меняется счётчик
static void nvs_save_cycles(uint32_t value) {
    nvs_handle_t h;  // Дескриптор для работы с NVS

    //    1. Открываем "lab3" в режиме чтения+запись
    //    NVS_READWRITE = можем и читать, и писать
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);

    // Если не удалось открыть
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS: Ошибка открытия '%s': %s",
                NVS_NS, esp_err_to_name(err));
        return;
    }

    // 2. Записываем новое значение в "cycle_count"
    err = nvs_set_u32(h, NVS_KEY_CYCLES, value);

    // 3. Проверяем успешность записи
    if (err == ESP_OK) {
        // 4. Подтверждаем запись
        //    Без коммита данные могут не сохраниться!
        nvs_commit(h);
        ESP_LOGI(TAG, "NVS: Сохранено значение циклов: %lu",
                (unsigned long)value);
    } else {
        ESP_LOGE(TAG, "NVS: Ошибка записи '%s': %s",
                NVS_KEY_CYCLES, esp_err_to_name(err));
    }

    // 5. Закрываем NVS_NS "lab3"
    nvs_close(h);
}

//  ===================================================================================================================

// Настройка рекламы
static esp_ble_adv_data_t advertising_data = {
    .set_scan_rsp = false,        // Не отправлять дополнительные scan response данные
    .include_name = true,         // Включать имя устройства в рекламу
    .include_txpower = true,      // Включать информацию о мощности передачи
    .min_interval = 0x0006,       // Минимальный интервал рекламы
    .max_interval = 0x0010,       // Максимальный интервал рекламы
    .appearance = 0x00,           // Внешний вид устройства
    .manufacturer_len = 0,        // Длина данных производителя (нет)
    .p_manufacturer_data = NULL,  // Данные производителя (нет)
    .service_data_len = 0,        // Длина данных сервиса (нет)
    .p_service_data = NULL,       // Данные сервиса (нет)
    .service_uuid_len = 0,        // Количество UUID сервисов в рекламе (0 = не включаем)
    .p_service_uuid = NULL,       // Список UUID сервисов (нет)
    .flag = (ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT),  // Флаги
    // ESP_BLE_ADV_FLAG_GEN_DISC = Общий режим обнаружения
    // ESP_BLE_ADV_FLAG_BREDR_NOT_SPT = Не поддерживает классический Bluetooth
};

// Параметры рекламы
static esp_ble_adv_params_t advertising_params = {
    .adv_int_min = 0x20,          // Минимальный интервал рекламы (32 * 0.625ms = 20ms)
    .adv_int_max = 0x40,          // Максимальный интервал (64 * 0.625ms = 40ms)
    .adv_type = ADV_TYPE_IND,     // Тип рекламы: неориентированная
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,  // Тип адреса: публичный
    .peer_addr = {0x00, },        // Адрес пира
    .peer_addr_type = BLE_ADDR_TYPE_PUBLIC, // Тип адреса пира
    .channel_map = ADV_CHNL_ALL,  // Карта каналов: использовать все 3 BLE канала
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,  // Фильтрация
};

// Функция для проверки включены ли уведомления для характеристики
static inline bool is_notify_enabled(uint8_t cccd_value[2]) {
    // Собираем 16-битное значение из двух байтов
    uint16_t value = (uint16_t)(cccd_value[1] << 8) | cccd_value[0];
    return (value == 0x0001);
}

// Запуск рекламы BLE
static void start_advertising(void) {
    // Эта функция начинает передачу рекламных пакетов
    esp_ble_gap_start_advertising(&advertising_params);

    ESP_LOGI(TAG, "Начало рекламы BLE");
}

// Отправка уведомления о новом значении счетчика циклов
static void notify_cycle_count(uint32_t count) {
    if (!is_connected || !is_notify_enabled(cycle_cccd)) {
        return;  // Не отправляем, если не подключены или уведомления выключены
    }

    if (cycle_handle[CYC_VAL_IDX] == 0) {
        return;  // Handle еще не инициализирован
    }

    // Отправляем уведомление
    esp_ble_gatts_send_indicate(
        gatts_interface,
        connection_id,            // ID подключения клиента
        cycle_handle[CYC_VAL_IDX], // Handle характеристики счетчика циклов
        sizeof(count),            // Размер данных
        (uint8_t *)&count,        // Данные
        false                     // false = Notification
    );
}

// Отправка уведомления о новом уровне батареи
static void notify_battery_level(uint8_t level) {
    if (!is_connected || !is_notify_enabled(battery_cccd)) {
        return;
    }

    if (battery_handle[BATT_VAL_IDX] == 0) {
        return;
    }

    // Отправляем уведомление об уровне батареи
    esp_ble_gatts_send_indicate(
        gatts_interface,
        connection_id,
        battery_handle[BATT_VAL_IDX],  // Handle характеристики уровня батареи
        sizeof(level),                  // Размер данных
        &level,                         // Данные (уровень батареи 0-100%)
        false                           // Notification
    );
}

//  ===================================================================================================================

// Обработчик прерывания таймера светодиода
static void IRAM_ATTR led_timer_interrupt_handler(void* arg) {
    timer_group_clr_intr_status_in_isr(LED_TIMER_GROUP, LED_TIMER_NUM);

    gpio_set_level(LED_PIN, led_state[current_step].led_state);

    const int total_steps = sizeof(led_state) / sizeof(led_state[0]);
    int previous_step = current_step;

    current_step = (current_step + 1) % total_steps;

    if (previous_step == total_steps - 1) {
        cycle_counter++;
        if (cycle_task_handle != NULL) {
            vTaskNotifyGiveFromISR(cycle_task_handle, NULL);
        }
    }

    timer_set_counter_value(LED_TIMER_GROUP, LED_TIMER_NUM, 0);

    timer_set_alarm_value(
        LED_TIMER_GROUP,
        LED_TIMER_NUM,
        (uint64_t)led_state[current_step].duration_ms * 1000ULL
    );

    timer_group_enable_alarm_in_isr(LED_TIMER_GROUP, LED_TIMER_NUM);
}

// Обработчик прерывания таймера батареи
static void IRAM_ATTR battery_timer_interrupt_handler(void* arg) {
    timer_group_clr_intr_status_in_isr(BATT_TIMER_GROUP, BATT_TIMER_NUM);

    timer_group_enable_alarm_in_isr(BATT_TIMER_GROUP, BATT_TIMER_NUM);

    if (battery_task_handle != NULL) {
        vTaskNotifyGiveFromISR(battery_task_handle, NULL);
    }
}

// Инициализация таймера для управления светодиодом
static void init_led_timer(void) {
    gpio_reset_pin(LED_PIN);

    gpio_set_direction(LED_PIN, GPIO_MODE_OUTPUT);

    gpio_set_level(LED_PIN, 0);

    timer_config_t timer_config = {
        .divider = 80,              // Делитель частоты: 80 МГц / 80 = 1 МГц
        .counter_dir = TIMER_COUNT_UP,  // Направление счета: вверх
        .counter_en = TIMER_PAUSE,      // Счетчик пока не запущен
        .alarm_en = TIMER_ALARM_EN,     // Включаем сигнализацию
        .auto_reload = false,           // Автоматическая перезагрузка: auto_reload = false, потому что каждый шаг мигания имеет разную длительность
    };

    // Если ошибка - выводит сообщение и перезагружает ESP32
    ESP_ERROR_CHECK(timer_init(LED_TIMER_GROUP, LED_TIMER_NUM, &timer_config));

    // Регистрируем обработчик прерывания
    ESP_ERROR_CHECK(timer_isr_register(
        LED_TIMER_GROUP,      // Группа таймеров
        LED_TIMER_NUM,        // Номер таймера в группе
        led_timer_interrupt_handler,  // Функция-обработчик
        NULL,                 // Аргумент, передаваемый в обработчик
        ESP_INTR_FLAG_IRAM,   // Флаги: разместить обработчик в IRAM
        NULL                  // Указатель для возврата handle
    ));

    current_step = 0;

    // Включаем светодиод согласно первому шагу
    gpio_set_level(LED_PIN, led_state[current_step].led_state);

    // Настраиваем значения таймера
    // Сбрасываем счетчик таймера в 0
    ESP_ERROR_CHECK(timer_set_counter_value(LED_TIMER_GROUP, LED_TIMER_NUM, 0));

    // Устанавливаем значение для сигнализации (alarm)
    // Когда счетчик достигнет этого значения, сработает прерывание
    ESP_ERROR_CHECK(timer_set_alarm_value(
        LED_TIMER_GROUP,
        LED_TIMER_NUM,
        (uint64_t)led_state[current_step].duration_ms * 1000ULL
    ));

    // Запускаем таймер
    ESP_ERROR_CHECK(timer_start(LED_TIMER_GROUP, LED_TIMER_NUM));

    // Логируем успешную инициализацию
    ESP_LOGI(TAG, "Таймер светодиода инициализирован");
    ESP_LOGI(TAG, "Начальный шаг: %d, длительность: %d мс, состояние: %s",
             current_step,
             led_state[current_step].duration_ms,
             led_state[current_step].led_state ? "ВКЛ" : "ВЫКЛ");
}

// Инициализация таймера батареи
static void init_battery_timer(void) {
    timer_config_t timer_config = {
        .divider = 80,              // Делитель частоты: 80 МГц / 80 = 1 МГц (как у светодиода)
        .counter_dir = TIMER_COUNT_UP,  // Счет вверх
        .counter_en = TIMER_PAUSE,      // Пока не запущен
        .alarm_en = TIMER_ALARM_EN,     // Включаем сигнализацию
        .auto_reload = true,            // Автоматическая перезагрузка ВКЛЮЧЕНА
    };

    // Инициализируем таймер
    ESP_ERROR_CHECK(timer_init(BATT_TIMER_GROUP, BATT_TIMER_NUM, &timer_config));

    // Регистрируем обработчик прерывания
    ESP_ERROR_CHECK(timer_isr_register(
        BATT_TIMER_GROUP,
        BATT_TIMER_NUM,
        battery_timer_interrupt_handler,
        NULL,
        ESP_INTR_FLAG_IRAM,
        NULL
    ));

    ESP_ERROR_CHECK(timer_set_counter_value(BATT_TIMER_GROUP, BATT_TIMER_NUM, 0));

    ESP_ERROR_CHECK(timer_set_alarm_value(
        BATT_TIMER_GROUP,
        BATT_TIMER_NUM,
        BATTERY_UPDATE_MS * 1000ULL  // 10,000 мс * 1000 = 10,000,000
    ));

    // Запускаем таймер
    ESP_ERROR_CHECK(timer_start(BATT_TIMER_GROUP, BATT_TIMER_NUM));

    // Логируем успешную инициализацию
    ESP_LOGI(TAG, "Таймер батареи инициализирован");
    ESP_LOGI(TAG, "Период обновления: %d мс (%.1f сек)",
             BATTERY_UPDATE_MS, BATTERY_UPDATE_MS / 1000.0);
}

// Задача FreeRTOS для обновления и отправки уровня батареи
static void battery_update_task(void *arg) {
    // Логируем запуск задачи
    ESP_LOGI(TAG, "Задача обновления батареи запущена (приоритет: %d)", uxTaskPriorityGet(NULL));

    // Локальная переменная для отслеживания последнего обработанного значения
    uint8_t last_reported_level = battery_level;

    // Бесконечный цикл задачи
    while (1) {
        // Ожидание сигнала от таймера батареи
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        // Таймер батареи сработал
        // Проверяем, что сервис батареи инициализирован и готов
        if (!battery_service_active || battery_handle[BATT_VAL_IDX] == 0) {
            ESP_LOGW(TAG, "Сервис батареи не готов, пропускаем обновление");
            continue;
        }

        // Разряжаем батарею
        if (battery_level > 0) {
            battery_level--;  // Уменьшаем на 1% каждые 10 секунд
        } else {
            ESP_LOGW(TAG, "Батарея разряжена!");
        }

        // Обновляем значение, которое будет отправлено по BLE
        battery_value = battery_level;

        // Обновляем значение в таблице атрибутов BLE
        esp_err_t update_result = esp_ble_gatts_set_attr_value(
            battery_handle[BATT_VAL_IDX],  // Handle характеристики уровня батареи
            sizeof(battery_value),         // Размер данных (1 байт)
            &battery_value                 // Данные (значение 0-100)
        );

        // Проверяем результат обновления
        if (update_result != ESP_OK) {
            ESP_LOGE(TAG, "Ошибка обновления значения батареи: %s",
                     esp_err_to_name(update_result));
        }

        // Отправляем уведомление
        notify_battery_level(battery_value);

        // Логируем изменение
        if (battery_level != last_reported_level) {
            ESP_LOGI(TAG, "Уровень батареи: %u%%", battery_value);
            last_reported_level = battery_level;

            // Дополнительная логика при критических уровнях
            if (battery_level == 20) {
                ESP_LOGW(TAG, "Батарея на 20% - рекомендуется зарядка");
            } else if (battery_level == 10) {
                ESP_LOGE(TAG, "Батарея на 10% - срочно требуется зарядка!");
            } else if (battery_level == 5) {
                ESP_LOGE(TAG, "Батарея на 5% - переход в режим экономии энергии");
            }
        }
    }
}

// Задача FreeRTOS для обработки счетчика циклов мигания
static void cycle_update_task(void *arg) {
    // Логируем запуск задачи
    ESP_LOGI(TAG, "Задача обновления счетчика циклов запущена (приоритет: %d)",
             uxTaskPriorityGet(NULL));

    uint32_t last_processed_cycles = cycle_counter;

    // Бесконечный цикл задачи
    while (1) {
        // Ожидание сигнала от таймера светодиода
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        // Задача проснулась
        if (!cycle_service_active || cycle_handle[CYC_VAL_IDX] == 0) {
            ESP_LOGW(TAG, "Сервис циклов не готов, пропускаем обновление");
            continue;
        }

        uint32_t current_cycles = cycle_counter;

        // Проверяем, изменилось ли значение с последней обработки
        if (current_cycles == last_processed_cycles) {
            ESP_LOGD(TAG, "Значение счетчика не изменилось (%lu), пропускаем",
                    (unsigned long)current_cycles);
            continue;
        }

        // Обновляем переменную последнего обработанного значения
        last_processed_cycles = current_cycles;

        // Обновляем значение, которое будет отправлено по BLE
        cycle_value = current_cycles;

        // Обновляем значение в таблице атрибутов BLE
        esp_err_t update_result = esp_ble_gatts_set_attr_value(
            cycle_handle[CYC_VAL_IDX],
            sizeof(cycle_value),
            (uint8_t *)&cycle_value
        );

        // Проверяем результат обновления
        if (update_result != ESP_OK) {
            ESP_LOGE(TAG, "Ошибка обновления счетчика циклов: %s",
                     esp_err_to_name(update_result));
        }

        // Отправляем уведомление клиенту
        notify_cycle_count(current_cycles);

        //  Сохраняем в NVS
        nvs_save_cycles(current_cycles);

        // Логируем изменение счетчика
        ESP_LOGI(TAG, "Счетчик циклов: %lu", (unsigned long)current_cycles);

        // Дополнительная логика при определенных значениях счетчика
        if (current_cycles % 10 == 0) {
            // Каждые 10 циклов
            ESP_LOGI(TAG, "Достигнуто %lu циклов мигания!",
                    (unsigned long)current_cycles);
        }
    }
}

// Обработчик событий GAP
static void gap_event_handler(esp_gap_ble_cb_event_t event,
                              esp_ble_gap_cb_param_t *param) {

    switch (event) {
        // =====================================================================
        // Событие: Рекламные данные успешно установлены
        // =====================================================================
        case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT: {
            // Это событие приходит после вызова esp_ble_gap_config_adv_data()
            ESP_LOGI(TAG, "Рекламные данные установлены (статус: %d)",
                     param->adv_data_cmpl.status);

            // Проверяем успешность установки
            if (param->adv_data_cmpl.status == ESP_BT_STATUS_SUCCESS) {
                ESP_LOGI(TAG, "Начинаем рекламу устройства...");
                start_advertising();
            } else {
                ESP_LOGE(TAG, "Ошибка установки рекламных данных: %d",
                         param->adv_data_cmpl.status);
            }
            break;
        }

        // =====================================================================
        // Событие: Реклама успешно начата
        // =====================================================================
        case ESP_GAP_BLE_ADV_START_COMPLETE_EVT: {
            // Это событие приходит после вызова esp_ble_gap_start_advertising()
            ESP_LOGI(TAG, "Реклама %s (статус: %d)",
                     param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS ?
                     "успешно начата" : "не удалась",
                     param->adv_start_cmpl.status);

            if (param->adv_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
                ESP_LOGE(TAG, "Не удалось начать рекламу, попробую снова через 5 сек");

                static int retry_count = 0;
                retry_count++;

                if (retry_count < 3) {  // Максимум 3 попытки
                    vTaskDelay(pdMS_TO_TICKS(5000));
                    ESP_LOGI(TAG, "Повторная попытка #%d начала рекламы", retry_count);
                    start_advertising();
                } else {
                    ESP_LOGE(TAG, "Превышено максимальное количество попыток");
                    retry_count = 0;
                }
            }
            break;
        }

        // =====================================================================
        // Событие: Реклама остановлена
        // =====================================================================
        case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT: {
            // Это событие приходит после вызова esp_ble_gap_stop_advertising()
            // BLE стек автоматически останавливает ее при подключении клиента
            ESP_LOGI(TAG, "Реклама остановлена (статус: %d)",
                     param->adv_stop_cmpl.status);
            break;
        }

        // =====================================================================
        // Событие: Параметры соединения обновлены
        // =====================================================================
        case ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT: {
            // Клиент запросил изменение параметров соединения
            ESP_LOGI(TAG, "Параметры соединения обновлены:");
            ESP_LOGI(TAG, "  - Интервал: %d * 1.25ms = %.2f ms",
                     param->update_conn_params.conn_int,
                     param->update_conn_params.conn_int * 1.25);
            ESP_LOGI(TAG, "  - Задержка (latency): %d циклов",
                     param->update_conn_params.latency);
            ESP_LOGI(TAG, "  - Таймаут: %d * 10ms = %d ms",
                     param->update_conn_params.timeout,
                     param->update_conn_params.timeout * 10);
            ESP_LOGI(TAG, "  - Статус: %d", param->update_conn_params.status);

            // Параметры соединения BLE:
            // - conn_int: интервал между пакетами (7.5ms - 4s)
            // - latency: сколько интервалов можно пропустить (0-499)
            // - timeout: время до отключения (10ms - 32s)
            break;
        }

        // =====================================================================
        // Событие: Ошибка установки имени устройства (НЕ ИСПОЛЬЗУЕТСЯ ВСЕ В Notification)
        // =====================================================================
        case ESP_GAP_BLE_SET_LOCAL_PRIVACY_COMPLETE_EVT: {
               ESP_LOGI(TAG, "Настройки приватности: %d",
                     param->local_privacy_cmpl.status);
            break;
        }

        // =====================================================================
        // Событие: Ошибка безопасности (НЕ ИСПОЛЬЗУЮ)
        // =====================================================================
        case ESP_GAP_BLE_SEC_REQ_EVT: {
            ESP_LOGI(TAG, "Запрос безопасности от клиента");
            break;
        }

        // =====================================================================
        // Событие: Завершение процесса аутентификации (НЕТУ!)
        // =====================================================================
        case ESP_GAP_BLE_AUTH_CMPL_EVT: {
            // Аутентификация завершена
            esp_bd_addr_t bd_addr;
            memcpy(bd_addr, param->ble_security.auth_cmpl.bd_addr, sizeof(esp_bd_addr_t));

            ESP_LOGI(TAG, "Аутентификация завершена для: " \
                     "%02X:%02X:%02X:%02X:%02X:%02X",
                     bd_addr[0], bd_addr[1], bd_addr[2],
                     bd_addr[3], bd_addr[4], bd_addr[5]);

            ESP_LOGI(TAG, "Статус: %d", param->ble_security.auth_cmpl.success);
            break;
        }

        // =====================================================================
        // Событие: Прочие события GAP
        // =====================================================================
        default: {
            // Логируем необработанные события для отладки
            ESP_LOGD(TAG, "Необработанное событие GAP: %d", event);
            // Полный список событий GAP (из esp_gap_ble_api.h):
            // ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT = 0,      /*!< Когда установка "сырых" рекламных данных завершена */
            // ESP_GAP_BLE_SCAN_RSP_DATA_RAW_SET_COMPLETE_EVT,     /*!< Когда установка "сырых" данных scan response завершена */
            // ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT,              /*!< Когда установка рекламных данных завершена */
            // ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT,         /*!< Когда установка данных scan response завершена */
            // ESP_GAP_BLE_ADV_START_COMPLETE_EVT,                 /*!< Когда запуск рекламы завершен */
            // ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT,                  /*!< Когда остановка рекламы завершена */
            // ESP_GAP_BLE_SCAN_START_COMPLETE_EVT,                /*!< Когда запуск сканирования завершен */
            // ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT,                 /*!< Когда остановка сканирования завершена */
            // ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT,                 /*!< Когда обновление параметров соединения завершено */
            // ESP_GAP_BLE_SET_PKT_LENGTH_COMPLETE_EVT,            /*!< Когда установка длины пакета завершена */
            // ESP_GAP_BLE_SET_LOCAL_PRIVACY_COMPLETE_EVT,         /*!< Когда установка локальных настроек приватности завершена */
            // ESP_GAP_BLE_REMOVE_BOND_DEV_COMPLETE_EVT,           /*!< Когда удаление связанного устройства завершено */
            // ESP_GAP_BLE_CLEAR_BOND_DEV_COMPLETE_EVT,            /*!< Когда очистка всех связанных устройств завершена */
            // ESP_GAP_BLE_GET_BOND_DEV_COMPLETE_EVT,              /*!< Когда получение списка связанных устройств завершено */
            // ESP_GAP_BLE_READ_RSSI_COMPLETE_EVT,                 /*!< Когда чтение RSSI завершено */
            // ESP_GAP_BLE_UPDATE_WHITELIST_COMPLETE_EVT,          /*!< Когда обновление белого списка завершено */
            // ESP_GAP_BLE_UPDATE_DUPLICATE_EXCEPTIONAL_LIST_COMPLETE_EVT, /*!< Когда обновление исключительного списка дубликатов завершено */
            // ESP_GAP_BLE_SET_CHANNELS_EVT,                       /*!< Когда установка BLE каналов завершена */
            // ESP_GAP_BLE_READ_CHANNELS_EVT,                      /*!< Когда чтение BLE каналов завершено */
            // ESP_GAP_BLE_ADD_WHITELIST_COMPLETE_EVT,             /*!< Когда добавление в белый список завершено */
            break;
        }
    }
}

// Обработчик событий GATT, отвечает за сервисы, характеристики и обмен данными
static void gatts_event_handler(esp_gatts_cb_event_t event,
                               esp_gatt_if_t gatts_if,  // Идентификатор интерфейса GATT (важен при нескольких приложениях)
                               esp_ble_gatts_cb_param_t *param) {

    // Обработка конкретных событий
    switch (event) {
        // =====================================================================
        // Событие: Приложение зарегистрировано в BLE стеке
        // =====================================================================
        case ESP_GATTS_REG_EVT: {
            // Это первое событие после esp_ble_gatts_app_register()
            ESP_LOGI(TAG, "GATT приложение зарегистрировано (interface: %d)",
                     gatts_if);

            // Сохраняем наш интерфейс GATT для будущих операций
            gatts_interface = gatts_if;

            // Устанавливаем имя устройства
            ESP_ERROR_CHECK(esp_ble_gap_set_device_name(DEVICE_NAME));
            ESP_LOGI(TAG, "Имя устройства установлено: %s", DEVICE_NAME);

            // Настраиваем рекламные данные
            // После успешной настройки сработает ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT
            esp_err_t adv_result = esp_ble_gap_config_adv_data(&advertising_data);
            if (adv_result != ESP_OK) {
                ESP_LOGE(TAG, "Ошибка настройки рекламных данных: %s",
                         esp_err_to_name(adv_result));
            } else {
                ESP_LOGI(TAG, "Рекламные данные отправлены на настройку");
            }

            // Создаем таблицы атрибутов для наших сервисов
            // Создаем сервис счетчика циклов (instance ID = 0)
            esp_err_t cycle_result = esp_ble_gatts_create_attr_tab(
                cycle_gatt_db,      // Таблица атрибутов
                gatts_if,           // Интерфейс GATT
                CYC_IDX_COUNT,      // Количество элементов в таблице
                0                   // Instance ID
            );

            if (cycle_result != ESP_OK) {
                ESP_LOGE(TAG, "Ошибка создания таблицы атрибутов циклов: %s",
                         esp_err_to_name(cycle_result));
            } else {
                ESP_LOGI(TAG, "Таблица атрибутов циклов создается...");
            }

            // Создаем сервис батареи (instance ID = 1)
            esp_err_t batt_result = esp_ble_gatts_create_attr_tab(
                battery_gatt_db,    // Таблица атрибутов батареи
                gatts_if,           // Интерфейс GATT
                BATT_IDX_COUNT,     // Количество элементов
                1                   // Instance ID
            );

            if (batt_result != ESP_OK) {
                ESP_LOGE(TAG, "Ошибка создания таблицы атрибутов батареи: %s",
                         esp_err_to_name(batt_result));
            } else {
                ESP_LOGI(TAG, "Таблица атрибутов батареи создается...");
            }

            break;
        }

        // =====================================================================
        // Событие: Таблица атрибутов создана
        // =====================================================================
        case ESP_GATTS_CREAT_ATTR_TAB_EVT: {
            // Это событие приходит после создания каждой таблицы атрибутов
            ESP_LOGI(TAG, "Таблица атрибутов создана (status: 0x%02x, inst_id: %d)",
                     param->add_attr_tab.status,
                     param->add_attr_tab.svc_inst_id);

            // Проверяем успешность создания
            if (param->add_attr_tab.status != ESP_GATT_OK) {
                ESP_LOGE(TAG, "Ошибка создания таблицы атрибутов: 0x%02x",
                         param->add_attr_tab.status);
                break;
            }

            // Определяем, какая таблица создана (по instance ID)
            if (param->add_attr_tab.svc_inst_id == 0) {
                // Сервис счетчика циклов

                // Копируем handles в наш массив
                memcpy(cycle_handle, param->add_attr_tab.handles,
                       sizeof(cycle_handle));

                ESP_LOGI(TAG, "Handles сервиса циклов:");
                ESP_LOGI(TAG, "  - Сервис: 0x%04X", cycle_handle[CYC_SVC_IDX]);
                ESP_LOGI(TAG, "  - Объявление характеристики: 0x%04X",
                         cycle_handle[CYC_CHAR_IDX]);
                ESP_LOGI(TAG, "  - Значение характеристики: 0x%04X",
                         cycle_handle[CYC_VAL_IDX]);
                ESP_LOGI(TAG, "  - CCCD дескриптор: 0x%04X",
                         cycle_handle[CYC_CCCD_IDX]);

                // Запускаем сервис
                // Без запуска сервис не будет виден клиентам
                esp_err_t start_result = esp_ble_gatts_start_service(
                    cycle_handle[CYC_SVC_IDX]
                );

                if (start_result != ESP_OK) {
                    ESP_LOGE(TAG, "Ошибка запуска сервиса циклов: %s",
                             esp_err_to_name(start_result));
                } else {
                    cycle_service_active = true;
                    ESP_LOGI(TAG, "Сервис счетчика циклов запущен и готов");
                }

            } else if (param->add_attr_tab.svc_inst_id == 1) {
                // Сервис батареи

                // Копируем handles
                memcpy(battery_handle, param->add_attr_tab.handles,
                       sizeof(battery_handle));

                ESP_LOGI(TAG, "Handles сервиса батареи:");
                ESP_LOGI(TAG, "  - Сервис: 0x%04X", battery_handle[BATT_SVC_IDX]);
                ESP_LOGI(TAG, "  - Объявление характеристики: 0x%04X",
                         battery_handle[BATT_CHAR_IDX]);
                ESP_LOGI(TAG, "  - Значение характеристики: 0x%04X",
                         battery_handle[BATT_VAL_IDX]);
                ESP_LOGI(TAG, "  - CCCD дескриптор: 0x%04X",
                         battery_handle[BATT_CCCD_IDX]);

                // Запускаем сервис
                esp_err_t start_result = esp_ble_gatts_start_service(
                    battery_handle[BATT_SVC_IDX]
                );

                if (start_result != ESP_OK) {
                    ESP_LOGE(TAG, "Ошибка запуска сервиса батареи: %s",
                             esp_err_to_name(start_result));
                } else {
                    battery_service_active = true;  // Сервис готов к работе!
                    ESP_LOGI(TAG, "Сервис батареи запущен и готов");
                }
            }

            break;
        }

        // =====================================================================
        // Событие: Клиент подключился
        // =====================================================================
        case ESP_GATTS_CONNECT_EVT: {
            // Клиент подключился к нашему устройству

            // Сохраняем информацию о подключении
            connection_id = param->connect.conn_id;  // ID подключения
            is_connected = true;                     // Устанавливаем флаг

            // Получаем MAC-адрес клиента
            uint8_t remote_addr[6];
            memcpy(remote_addr, param->connect.remote_bda, 6);

            ESP_LOGI(TAG, "Клиент подключился:");
            ESP_LOGI(TAG, "  - Connection ID: %d", connection_id);
            ESP_LOGI(TAG, "  - MAC-адрес: %02X:%02X:%02X:%02X:%02X:%02X",
                     remote_addr[0], remote_addr[1], remote_addr[2],
                     remote_addr[3], remote_addr[4], remote_addr[5]);
            ESP_LOGI(TAG, "  - Интервал соединения: %d",
                     param->connect.conn_params.interval);
            ESP_LOGI(TAG, "  - Задержка: %d",
                     param->connect.conn_params.latency);
            ESP_LOGI(TAG, "  - Таймаут: %d",
                     param->connect.conn_params.timeout);

            // Реклама автоматически останавливается при подключении
            break;
        }

        // =====================================================================
        // Событие: Клиент отключился
        // =====================================================================
        case ESP_GATTS_DISCONNECT_EVT: {
            // Клиент отключился

            ESP_LOGI(TAG, "Клиент отключился:");
            ESP_LOGI(TAG, "  - Connection ID: %d", param->disconnect.conn_id);
            ESP_LOGI(TAG, "  - Причина: 0x%02X", param->disconnect.reason);

            // Сбрасываем состояние подключения
            is_connected = false;
            connection_id = 0xFFFF;

            // Сбрасываем CCCD
            cycle_cccd[0] = 0x00;
            cycle_cccd[1] = 0x00;
            battery_cccd[0] = 0x00;
            battery_cccd[1] = 0x00;

            ESP_LOGI(TAG, "CCCD сброшены (уведомления отключены)");

            // Начинаем рекламироваться снова
            ESP_LOGI(TAG, "Возобновление рекламы...");
            start_advertising();

            break;
        }

        // =====================================================================
        // Событие: Клиент записал значение
        // =====================================================================
        case ESP_GATTS_WRITE_EVT: {
            // Клиент отправил данные

            // Проверяем, что это не подготовительная запись
            // (подготовительные записи используются для больших данных)
            //  НЕ ИСПОЛЬЗУЮ
            if (param->write.is_prep) {
                ESP_LOGI(TAG, "Подготовительная запись, handle: 0x%04X, длина: %d",
                         param->write.handle, param->write.len);
                break;
            }

            // Логируем информацию о записи
            ESP_LOGI(TAG, "Клиент записал данные:");
            ESP_LOGI(TAG, "  - Handle: 0x%04X", param->write.handle);
            ESP_LOGI(TAG, "  - Длина: %d байт", param->write.len);

            // Выводим данные в hex формате
            if (param->write.len > 0) {
                ESP_LOGI(TAG, "  - Данные (hex):");
                char hex_buffer[100] = "";
                for (int i = 0; i < param->write.len && i < 20; i++) {
                    char byte_str[4];
                    snprintf(byte_str, sizeof(byte_str), "%02X ", param->write.value[i]);
                    strcat(hex_buffer, byte_str);
                }
                ESP_LOGI(TAG, "    %s", hex_buffer);
            }

            // Определяем, куда записал клиент
            if (param->write.handle == cycle_handle[CYC_CCCD_IDX]) {
                // Клиент записал в CCCD характеристик циклов

                // Проверяем длину (CCCD всегда 2 байта)
                if (param->write.len == 2) {
                    cycle_cccd[0] = param->write.value[0];
                    cycle_cccd[1] = param->write.value[1];

                    uint16_t cccd_value = (cycle_cccd[1] << 8) | cycle_cccd[0];

                    ESP_LOGI(TAG, "CCCD циклов обновлен: 0x%04X", cccd_value);

                    // Определяем, что хочет клиент
                    if (cccd_value == 0x0000) {
                        ESP_LOGI(TAG, "  - Уведомления ВЫКЛЮЧЕНЫ");
                    } else if (cccd_value == 0x0001) {
                        ESP_LOGI(TAG, "  - Уведомления ВКЛЮЧЕНЫ");
                    } else if (cccd_value == 0x0002) {
                        ESP_LOGI(TAG, "  - Индикации ВКЛЮЧЕНЫ");
                    } else {
                        ESP_LOGW(TAG, "  - Неизвестное значение CCCD");
                    }
                } else {
                    ESP_LOGW(TAG, "Неправильная длина CCCD: %d (ожидалось 2)",
                            param->write.len);
                }

            } else if (param->write.handle == battery_handle[BATT_CCCD_IDX]) {
                // Клиент записал в CCCD характеристики батареи

                if (param->write.len == 2) {
                    battery_cccd[0] = param->write.value[0];
                    battery_cccd[1] = param->write.value[1];

                    uint16_t cccd_value = (battery_cccd[1] << 8) | battery_cccd[0];

                    ESP_LOGI(TAG, "CCCD батареи обновлен: 0x%04X", cccd_value);

                    if (cccd_value == 0x0000) {
                        ESP_LOGI(TAG, "  - Уведомления ВЫКЛЮЧЕНЫ");
                    } else if (cccd_value == 0x0001) {
                        ESP_LOGI(TAG, "  - Уведомления ВКЛЮЧЕНЫ");
                    } else {
                        ESP_LOGW(TAG, "  - Неизвестное значение CCCD");
                    }
                }

            } else if (param->write.handle == cycle_handle[CYC_VAL_IDX]) {
                // Клиент попытался записать в значение характеристик циклов
                ESP_LOGW(TAG, "Попытка записи в read-only характеристику циклов");

            } else if (param->write.handle == battery_handle[BATT_VAL_IDX]) {
                // Клиент попытался записать в значение характеристик батареи
                ESP_LOGW(TAG, "Попытка записи в read-only характеристику батареи");

            } else {
                // Неизвестный handle
                ESP_LOGW(TAG, "Запись в неизвестный handle: 0x%04X",
                        param->write.handle);
            }

            break;
        }

        // =====================================================================
        // Событие: Клиент читает значение
        // =====================================================================
        case ESP_GATTS_READ_EVT: {
            // Клиент запросил чтение характеристики

            ESP_LOGD(TAG, "Клиент читает handle: 0x%04X", param->read.handle);

            if (param->read.handle == cycle_handle[CYC_VAL_IDX]) {
                ESP_LOGD(TAG, "  - Чтение счетчика циклов: %lu",
                        (unsigned long)cycle_counter);
            } else if (param->read.handle == battery_handle[BATT_VAL_IDX]) {
                ESP_LOGD(TAG, "  - Чтение уровня батареи: %u%%", battery_level);
            }

            break;
        }

        // =====================================================================
        // Событие: MTU обновлен (максимальный размер пакета)
        // =====================================================================
        case ESP_GATTS_MTU_EVT: {

            ESP_LOGI(TAG, "MTU обновлен: %d байт", param->mtu.mtu);

            // Стандартный MTU BLE: 23 байта (20 байт данных + 3 байта заголовка)
            // После обновления MTU можно отправлять пакеты большего размера
            // Например, 247 байт для ESP32
            break;
        }

        // =====================================================================
        // Событие: Подтверждение уведомления/индикации (У меня Notification)
        // =====================================================================
        case ESP_GATTS_CONF_EVT: {
            // Клиент подтвердил получение индикации
            if (param->conf.status == ESP_GATT_OK) {
                ESP_LOGI("BLE", "Клиент подтвердил индикацию");
                ESP_LOGI("BLE", "Conn ID: %d, Handle: %d",
                         param->conf.conn_id,
                         param->conf.handle);
            } else {
                ESP_LOGE("BLE", "Ошибка подтверждения: 0x%02x",
                         param->conf.status);
            }
            break;
        }

        // =====================================================================
        // Прочие события GATT
        // =====================================================================
        default: {
            // Логируем необработанные события для отладки
            ESP_LOGD(TAG, "Необработанное событие GATT: %d", event);

            // Полный список событий GATT (неполный):
            // ESP_GATTS_REG_EVT                 - регистрация приложения
            // ESP_GATTS_READ_EVT                - чтение характеристики
            // ESP_GATTS_WRITE_EVT               - запись в характеристику
            // ESP_GATTS_EXEC_WRITE_EVT          - выполнение подготовительной записи
            // ESP_GATTS_MTU_EVT                 - обновление MTU
            // ESP_GATTS_CONF_EVT                - подтверждение (indication)
            // ESP_GATTS_CREATE_EVT              - создание сервиса (устарело)
            // ESP_GATTS_ADD_INCL_SRVC_EVT       - добавление включенного сервиса
            // ESP_GATTS_ADD_CHAR_EVT            - добавление характеристики
            // ESP_GATTS_ADD_CHAR_DESCR_EVT      - добавление дескриптора
            // ESP_GATTS_DELETE_EVT              - удаление сервиса
            // ESP_GATTS_START_EVT               - запуск сервиса
            // ESP_GATTS_STOP_EVT                - остановка сервиса
            // ESP_GATTS_CONNECT_EVT             - подключение клиента
            // ESP_GATTS_DISCONNECT_EVT          - отключение клиента
            // ESP_GATTS_OPEN_EVT                - открытие соединения (устарело)
            // ESP_GATTS_CANCEL_OPEN_EVT         - отмена открытия
            // ESP_GATTS_CLOSE_EVT               - закрытие соединения
            // ESP_GATTS_LISTEN_EVT              - начало прослушивания
            // ESP_GATTS_CONGEST_EVT             - перегрузка (congestion)
            // ESP_GATTS_RESPONSE_EVT            - ответ на запрос
            // ESP_GATTS_CREAT_ATTR_TAB_EVT      - создание таблицы атрибутов
            // ESP_GATTS_SET_ATTR_VAL_EVT        - установка значения атрибута
            // ESP_GATTS_SEND_SERVICE_CHANGE_EVT - отправка Service Changed
            break;
        }
    }
}

// Инициализация Bluetooth Low Energy (BLE) стека ESP32
static void init_ble(void) {
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "НАЧАЛО ИНИЦИАЛИЗАЦИИ BLE СТЕКА");
    ESP_LOGI(TAG, "========================================");

    // =========================================================================
    // ШАГ 1: Освобождение памяти классического Bluetooth
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 1: Освобождение памяти классического Bluetooth");

    // ESP32 поддерживает три режима работы Bluetooth:
    // 1. ESP_BT_MODE_IDLE - отключен
    // 2. ESP_BT_MODE_BLE - только BLE
    // 3. ESP_BT_MODE_CLASSIC_BT - только классический Bluetooth
    // 4. ESP_BT_MODE_BTDM - Dual Mode (BLE + Classic)

    // Используем только BLE, поэтому освобождаем память под классический Bluetooth
    // Это экономит примерно 70 КБ оперативной памяти
    esp_err_t mem_result = esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);

    if (mem_result == ESP_OK) {
        ESP_LOGI(TAG, "Память классического Bluetooth освобождена");
    } else if (mem_result == ESP_ERR_INVALID_ARG) {
        // Эта ошибка нормальна в двух случаях:
        // 1. Память уже была освобождена ранее
        // 2. Контроллер Bluetooth уже инициализирован
        ESP_LOGW(TAG, "Память уже освобождена или контроллер активен");
    } else {
        ESP_LOGW(TAG, "Не удалось освободить память: %s",
                 esp_err_to_name(mem_result));
    }

    // =========================================================================
    // ШАГ 2: Конфигурация контроллера Bluetooth
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 2: Конфигурация контроллера Bluetooth");

    // Используем конфигурацию по умолчанию
    // BT_CONTROLLER_INIT_CONFIG_DEFAULT() - макрос, который заполняет структуру
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();

    // Давайте посмотрим, что входит в конфигурацию по умолчанию:
    // {
    //     .config_version = CONFIG_VERSION,          // Версия конфигурации
    //     .bluetooth_mode = ESP_BT_MODE_BLE,         // Режим: только BLE
    //     .ble_max_conn = 3,                         // Макс. BLE соединений: 3
    //     .bt_max_acl_conn = 7,                      // Макс. ACL соединений (для Classic)
    //     .bt_max_sync_conn = 3,                     // Макс. синхронных соединений
    //     .auto_latency = false,                     // Автоматическая задержка
    //     .bt_legacy_auth_vs_evt = false,            // Устаревшая аутентификация
    //     .bt_sca = ESP_BT_SCA_250_500PPM,           // Clock Accuracy
    //     .magic = ESP_BT_CONTROLLER_CONFIG_MAGIC_VAL // Магическое число для проверки
    // }

    ESP_LOGI(TAG, "Конфигурация загружена: режим BLE, макс. соединений: %d",
             bt_cfg.ble_max_conn);

    // =========================================================================
    // ШАГ 3: Инициализация контроллера Bluetooth
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 3: Инициализация контроллера Bluetooth");

    // esp_bt_controller_init() выполняет:
    // 1. Проверяет конфигурацию
    // 2. Выделяет память для контроллера
    // 3. Настраивает аппаратные регистры
    // 4. Подготавливает драйверы низкого уровня
    esp_err_t init_result = esp_bt_controller_init(&bt_cfg);

    if (init_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка инициализации: %s", esp_err_to_name(init_result));

        // Возможные ошибки и их причины:
        // ESP_ERR_INVALID_ARG   - неверные параметры конфигурации
        // ESP_ERR_INVALID_STATE - контроллер уже инициализирован
        // ESP_ERR_NO_MEM        - недостаточно памяти
        // ESP_FAIL              - другая ошибка

        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Контроллер Bluetooth инициализирован");

    // =========================================================================
    // ШАГ 4: Включение контроллера Bluetooth
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 4: Включение контроллера Bluetooth");

    esp_err_t enable_result = esp_bt_controller_enable(ESP_BT_MODE_BLE);

    if (enable_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка включения: %s", esp_err_to_name(enable_result));

        // Если не удалось включить, нужно деинициализировать
        esp_bt_controller_deinit();
        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Контроллер Bluetooth включен (режим BLE)");

    // =========================================================================
    // ШАГ 5: Инициализация Bluedroid
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 5: Инициализация Bluedroid");

    // Что такое Bluedroid?
    // - Стек протоколов Bluetooth от Google
    // - Первоначально разработан для Android
    // - Включает реализации GAP, GATT, SMP, ATT протоколов
    // - Адаптирован для ESP32

    esp_err_t bluedroid_init_result = esp_bluedroid_init();

    if (bluedroid_init_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка инициализации Bluedroid: %s",
                 esp_err_to_name(bluedroid_init_result));

        // Откатываем изменения в обратном порядке
        esp_bt_controller_disable();
        esp_bt_controller_deinit();
        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Bluedroid инициализирован");

    // =========================================================================
    // ШАГ 6: Включение Bluedroid
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 6: Включение Bluedroid");

    esp_err_t bluedroid_enable_result = esp_bluedroid_enable();

    if (bluedroid_enable_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка включения Bluedroid: %s",
                 esp_err_to_name(bluedroid_enable_result));

        // Откат
        esp_bluedroid_deinit();
        esp_bt_controller_disable();
        esp_bt_controller_deinit();
        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Bluedroid включен");

    // =========================================================================
    // ШАГ 7: Регистрация обработчика событий GAP
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 7: Регистрация обработчика событий GAP");

    // GAP (Generic Access Profile) отвечает за:
    // - Рекламу устройства (Advertising)
    // - Сканирование других устройств
    // - Установление соединений
    // - Безопасность на уровне устройства

    esp_err_t gap_register_result = esp_ble_gap_register_callback(gap_event_handler);

    if (gap_register_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка регистрации GAP обработчика: %s",
                 esp_err_to_name(gap_register_result));

        // Откат
        esp_bluedroid_disable();
        esp_bluedroid_deinit();
        esp_bt_controller_disable();
        esp_bt_controller_deinit();
        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Обработчик GAP зарегистрирован");

    // =========================================================================
    // ШАГ 8: Регистрация обработчика событий GATT
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 8: Регистрация обработчика событий GATT");

    // GATT (Generic Attribute Profile) отвечает за:
    // - Сервисы и характеристики
    // - Чтение/запись данных
    // - Уведомления и индикации
    // - Отношения между сервисами

    esp_err_t gatts_register_result = esp_ble_gatts_register_callback(gatts_event_handler);

    if (gatts_register_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка регистрации GATT обработчика: %s",
                 esp_err_to_name(gatts_register_result));

        // Откат
        esp_bluedroid_disable();
        esp_bluedroid_deinit();
        esp_bt_controller_disable();
        esp_bt_controller_deinit();
        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Обработчик GATT зарегистрирован");

    // =========================================================================
    // ШАГ 9: Регистрация моего GATT приложения
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 9: Регистрация GATT приложения (ID: %d)", GATTS_APP_ID);

    // Что делает esp_ble_gatts_app_register()?
    // 1. Выделяет ресурсы для приложения в стеке BLE
    // 2. Создает очередь событий для приложения
    // 3. Возвращает ESP_GATTS_REG_EVT в обработчик
    // 4. В событии передает gatts_if (интерфейс GATT)

    esp_err_t app_register_result = esp_ble_gatts_app_register(GATTS_APP_ID);

    if (app_register_result != ESP_OK) {
        ESP_LOGE(TAG, "Ошибка регистрации приложения: %s",
                 esp_err_to_name(app_register_result));

        // Откат
        esp_bluedroid_disable();
        esp_bluedroid_deinit();
        esp_bt_controller_disable();
        esp_bt_controller_deinit();
        ESP_LOGE(TAG, "Инициализация BLE прервана!");
        return;
    }

    ESP_LOGI(TAG, "Приложение зарегистрировано, ожидаем ESP_GATTS_REG_EVT");

    // =========================================================================
    // ШАГ 10: Дополнительные настройки
    // =========================================================================
    ESP_LOGI(TAG, "Шаг 10: Дополнительные настройки");

    ESP_LOGI(TAG, "Дополнительные настройки пропущены (используются по умолчанию)");

    // =========================================================================
    // Успешное завершение
    // =========================================================================
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "BLE СТЕК УСПЕШНО ИНИЦИАЛИЗИРОВАН!");
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "Состояние системы:");
    ESP_LOGI(TAG, "  - Контроллер Bluetooth: ИНИЦИАЛИЗИРОВАН И ВКЛЮЧЕН");
    ESP_LOGI(TAG, "  - Bluedroid: ВКЛЮЧЕН");
    ESP_LOGI(TAG, "  - Обработчики GAP/GATT: ЗАРЕГИСТРИРОВАНЫ");
    ESP_LOGI(TAG, "  - Приложение GATT: ОЖИДАНИЕ РЕГИСТРАЦИИ");
    ESP_LOGI(TAG, "");
    ESP_LOGI(TAG, "Следующие ожидаемые события:");
    ESP_LOGI(TAG, "  1. ESP_GATTS_REG_EVT - регистрация приложения");
    ESP_LOGI(TAG, "  2. ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT - настройка рекламы");
    ESP_LOGI(TAG, "  3. Реклама начнется автоматически");
    ESP_LOGI(TAG, "========================================");
}

void app_main(void) {
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "ЗАПУСК ПРИЛОЖЕНИЯ ESP32 BLE LAB2");
    ESP_LOGI(TAG, "========================================");

    // =========================================================================
    // ЭТАП 1: ОБЯЗАТЕЛЬНАЯ инициализация NVS для Bluetooth
    // =========================================================================
    ESP_LOGI(TAG, "Инициализация NVS для Bluetooth...");

    esp_err_t ret = nvs_flash_init();

    // Обработка самых частых ошибок NVS
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Ошибка NVS: %s", esp_err_to_name(ret));
        ESP_LOGW(TAG, "Очистка и повторная инициализация NVS...");

        // Простая очистка и повторная инициализация
        nvs_flash_erase();  // Без проверки ошибок для простоты
        nvs_flash_init();   // Снова пытаемся инициализировать
    }
    ESP_LOGI(TAG, "NVS инициализирован");

    nvs_load_cycles();
    cycle_value = cycle_counter;

    // =========================================================================
    // ЭТАП 2: Инициализация периферии
    // =========================================================================
    ESP_LOGI(TAG, "Инициализация периферии...");

    init_led_timer();      // Таймер светодиода
    init_battery_timer();  // Таймер "батареи"

    ESP_LOGI(TAG, "Периферия инициализирована");

    // =========================================================================
    // ЭТАП 3: Создание задач FreeRTOS
    // =========================================================================
    ESP_LOGI(TAG, "Создание задач...");

    // Создаем задачу для "батареи"
    xTaskCreate(
        battery_update_task,   // Функция
        "battery_task",        // Имя (для отладки)
        2048,                  // Размер стека
        NULL,                  // Аргументы
        5,                     // Приоритет
        &battery_task_handle   // Сохраняем handle
    );

    // Создаем задачу для счётчика циклов
    xTaskCreate(
        cycle_update_task,     // Функция
        "cycle_task",          // Имя
        2048,                  // Размер стека
        NULL,                  // Аргументы
        5,                     // Приоритет
        &cycle_task_handle     // Сохраняем handle
    );

    ESP_LOGI(TAG, "Задачи созданы");

    // =========================================================================
    // ЭТАП 4: Инициализация BLE стека
    // =========================================================================
    ESP_LOGI(TAG, "Инициализация BLE стека...");
    init_ble();

    // =========================================================================
    // ЭТАП 5: Система запущена
    // =========================================================================
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "СИСТЕМА ЗАПУЩЕНА И ГОТОВА К РАБОТЕ");
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "Что должно работать:");
    ESP_LOGI(TAG, "  1. Светодиод GPIO23: мигает по программе");
    ESP_LOGI(TAG, "  2. BLE устройство: видно как '%s'", DEVICE_NAME);
    ESP_LOGI(TAG, "  3. Сервисы: Battery (0x180F) и Custom Cycle (0xFFF0)");
    ESP_LOGI(TAG, "  4. Уведомления: при изменении данных");
    ESP_LOGI(TAG, "========================================");
}