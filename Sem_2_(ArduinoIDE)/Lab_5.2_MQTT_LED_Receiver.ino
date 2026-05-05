// Библиотеки (из примера AsyncMQTT_ESP32.h)
#include <WiFi.h>

extern "C" {
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
}
#include <AsyncMQTT_ESP32.h>

#define LAB_1_INSERT

// #define MQTT и WiFi
#define MQTT_HOST "88.204.56.186"
#define MQTT_PORT 1883

#define WIFI_SSID "VASILYKONOVALOV"
#define WIFI_PASSWORD "REUhzxP1"

// Топики
const char* command_topic = "esp1/command";  // топик для передачи команд
const char* status_topic = "esp2/status";    // топик для отправки статуса ESP2 (подключился)

AsyncMqttClient mqttClient;
TimerHandle_t mqttReconnectTimer;
TimerHandle_t wifiReconnectTimer;


#ifdef LAB_1_INSERT
bool ESP2_ON = false;

#define LED_PIN 23  //Диод на пине №23

//Перечисление состояний
typedef enum {
  STATE_ON,
  STATE_BLINK_50,
  STATE_BLINK_10,
  STATE_OFF,
  NUMBER_OF_STATE
} STATE;

//Массив таймера состояний, каждому состоянию выше соответствует элемент таймера
unsigned int STATE_TIME[4]{
  10 * 1000,  //STATE_ON
  30 * 1000,  //STATE_BLINK_50
  30 * 1000,  //STATE_BLINK_10
  10 * 1000   //STATE_OFF
};

//Массив для таймера скважности
unsigned int BLINK_TIME[3]{
  5 * 1000,  //5 секунд (50% скважности от 10 секунд)
  1 * 1000,  //1 секунда (10% скважности от 10 секунд)
  9 * 1000   // 9 секунд (длительность паузы для 10% скважности)
};

//Глобальные переменные
STATE current_state;        //Текущее состояние
TimerHandle_t state_timer;  //Таймер состояния
TimerHandle_t blink_timer;  //Таймер моргания
bool LED_STATE;             //Переменная состояния диода

//Инициализациия Таймера Состояний
void initStateTimer() {
  state_timer = xTimerCreate(
    "State Timer",
    pdMS_TO_TICKS(STATE_TIME[current_state]),
    pdFALSE,
    (void*)0,
    callStateTimer);
}

//Инициализация Таймера Мерцания
void initBlinkTimer() {
  blink_timer = xTimerCreate(
    "Blink Timer",
    pdMS_TO_TICKS(BLINK_TIME[0]),
    pdFALSE,
    (void*)1,
    callBlinkTimer);
}

//Коллбек для Таймера Мерцания
void callBlinkTimer(TimerHandle_t xTimer) {
  LED_STATE = !LED_STATE;
  digitalWrite(LED_PIN, LED_STATE);

  // Меняем период в зависимости от фазы и состояния
  if (current_state == STATE_BLINK_50) {
    if (LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0);  // 5 сек горит
      //Serial.println("LED_ON");
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0);  // 5 сек не горит
      //Serial.println("LED_OFF");
    }
  } else if (current_state == STATE_BLINK_10) {
    if (LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0);  // 1 сек горит
      //Serial.println("LED_ON");
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[2]), 0);  // 9 сек не горит
      //Serial.println("LED_OFF");
    }
  }
}

//Коллбек для Таймера Состояния
void callStateTimer(TimerHandle_t xTimer) {
  stateUpdate();
  xTimerChangePeriod(state_timer, pdMS_TO_TICKS(STATE_TIME[current_state]), 0);
}

// Функция изменения состояния
void stateUpdate() {
  current_state = (STATE)((current_state + 1) % NUMBER_OF_STATE);
  uint16_t packetIdPubState;
  switch (current_state) {
    case STATE_ON:
      LED_STATE = true;
      digitalWrite(LED_PIN, LED_STATE);
      printSeparationLine();
      Serial.println("STATE_ON");
      //Serial.println("LED_ON");
      packetIdPubState = mqttClient.publish(status_topic, 1, false, "STATE_ON");
      break;

    case STATE_BLINK_50:
      LED_STATE = false;
      digitalWrite(LED_PIN, LED_STATE);
      printSeparationLine();
      //Serial.println("LED_OFF");
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0);
      xTimerStart(blink_timer, 0);
      Serial.println("STATE_BLINK_50%");
      packetIdPubState = mqttClient.publish(status_topic, 1, false, "STATE_BLINK_50%");
      break;

    case STATE_BLINK_10:
      LED_STATE = false;
      digitalWrite(LED_PIN, LED_STATE);
      printSeparationLine();
      //Serial.println("LED_OFF");
      xTimerStop(blink_timer, 0);
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0);
      xTimerStart(blink_timer, 0);
      Serial.println("STATE_BLINK_10%");
      packetIdPubState = mqttClient.publish(status_topic, 1, false, "STATE_BLINK_10%");
      break;

    case STATE_OFF:
      xTimerStop(blink_timer, 0);
      LED_STATE = false;
      digitalWrite(LED_PIN, LED_STATE);
      printSeparationLine();
      Serial.println("STATE_OFF");
      //Serial.println("LED_OFF");
      packetIdPubState = mqttClient.publish(status_topic, 1, false, "STATE_OFF");
      break;
  }
}

#endif

void printSeparationLine() {
  Serial.println("************************************************");
}

void connectToWifi() {
  printSeparationLine();
  Serial.println("Connecting to Wi-Fi...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void connectToMqtt() {
  printSeparationLine();
  Serial.println("Connecting to MQTT...");
  mqttClient.connect();
}

// коллбек для вайфай
void WiFiEvent(WiFiEvent_t event) {
  switch (event) {
    //  WiFi инициализирован
    case ARDUINO_EVENT_WIFI_READY:
      printSeparationLine();
      Serial.println("WiFi ready");
      break;

    //  WiFi запущен в режиме клиента
    case ARDUINO_EVENT_WIFI_STA_START:
      printSeparationLine();
      Serial.println("WiFi STA starting");
      break;

    //  Установил соединение с точкой доступа (ЕЩЕ НЕ ПОЛУЧИЛ IP, ТОЛЬКО НА УРОВНЕ MAC)
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      printSeparationLine();
      Serial.println("WiFi STA connected");
      break;

    //  Получил IP (Полное подключение, можно подключать сервисы)
    case ARDUINO_EVENT_WIFI_STA_GOT_IP6:
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      printSeparationLine();
      Serial.println("WiFi connected");
      Serial.print("IP address:");
      Serial.println(WiFi.localIP());
      connectToMqtt();  // Подключаемся к MQTT
      xTimerStop(wifiReconnectTimer, 0);
      break;

    //  Устройство потеряло IP
    case ARDUINO_EVENT_WIFI_STA_LOST_IP:
      printSeparationLine();
      Serial.println("WiFi lost IP");
      break;

    //  Потеряно подключение к точке доступа
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      printSeparationLine();
      Serial.println("WiFi lost connection");
      xTimerStop(mqttReconnectTimer, 0);  // ensure we don't reconnect to MQTT while reconnecting to Wi-Fi _____(Коментарий из примера библиотеки AsyncMQTT_ESP32.h)
      xTimerStart(wifiReconnectTimer, 0);
      break;

    default:
      break;
  }
}

//  Коллбек MQTT при подключении
void onMqttConnect(bool sessionPresent) {
  Serial.print("Connected to MQTT broker: ");
  Serial.print(MQTT_HOST);
  Serial.print(", port: ");
  Serial.println(MQTT_PORT);
  Serial.print("Status_topic: ");
  Serial.println(status_topic);

  uint16_t packetIdPubState = mqttClient.publish(status_topic, 1, false, "ESP_2 connect");
  printSeparationLine();
  Serial.print("Publishing at QoS 1, packetId: ");
  Serial.println(packetIdPubState);

  packetIdPubState = mqttClient.subscribe(command_topic, 1);
}

void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
  (void)reason;  // Не обрабатываем

  printSeparationLine();
  Serial.println("Disconnected from MQTT.");

  if (WiFi.isConnected()) {
    xTimerStart(mqttReconnectTimer, 0);
  }
}

void onMqttSubscribe(const uint16_t& packetId, const uint8_t& qos) {
  printSeparationLine();
  Serial.println("Subscribe acknowledged.");
  Serial.print("  packetId: ");
  Serial.println(packetId);
  Serial.print("  qos: ");
  Serial.println(qos);
}

void onMqttUnsubscribe(const uint16_t& packetId) {
  printSeparationLine();
  Serial.println("Unsubscribe acknowledged.");
  Serial.print("  packetId: ");
  Serial.println(packetId);
}

void onMqttMessage(char* topic, char* payload, const AsyncMqttClientMessageProperties& properties,
                   const size_t& len, const size_t& index, const size_t& total) {
  String message;
  for (size_t i = 0; i < len; i++) {
    message += payload[i];
  }

  if (message == "ON") {
    ESP2_ON = true;
    Serial.println("ESP1______ON");
  } else if (message == "OFF") {
    ESP2_ON = false;
    Serial.println("ESP1______OFF");
  }

  printSeparationLine();
  Serial.println("Publish received.");
  Serial.print("  topic: ");
  Serial.println(topic);
  Serial.print("  Msg: ");
  Serial.println(payload);
  Serial.print("  qos: ");
  Serial.println(properties.qos);
  Serial.print("  dup: ");
  Serial.println(properties.dup);
  Serial.print("  retain: ");
  Serial.println(properties.retain);
}

void setup() {
  Serial.begin(115200);

  while (!Serial && millis() < 5000)
    ;

  delay(500);

  Serial.println("ESP2 ON");

  mqttReconnectTimer = xTimerCreate("mqttTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0,
                                    reinterpret_cast<TimerCallbackFunction_t>(connectToMqtt));
  wifiReconnectTimer = xTimerCreate("wifiTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0,
                                    reinterpret_cast<TimerCallbackFunction_t>(connectToWifi));

  WiFi.onEvent(WiFiEvent);

  mqttClient.onConnect(onMqttConnect);
  mqttClient.onDisconnect(onMqttDisconnect);
  mqttClient.onSubscribe(onMqttSubscribe);
  mqttClient.onUnsubscribe(onMqttUnsubscribe);
  mqttClient.onMessage(onMqttMessage);

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);

  connectToWifi();

  printSeparationLine();
  uint16_t packetIdPubState = mqttClient.publish(status_topic, 1, true, "ESP2 READY");

  //----------------------------------------------
#ifdef LAB_1_INSERT

  pinMode(LED_PIN, OUTPUT);

  initStateTimer();
  initBlinkTimer();

  current_state = STATE_ON;
#endif
}

bool temp_ESP2_ON = false;

void loop() {
  if (temp_ESP2_ON != ESP2_ON) {
    temp_ESP2_ON = ESP2_ON;
    if (ESP2_ON) {
      current_state = (STATE)((current_state - 1) % NUMBER_OF_STATE);
      stateUpdate();
      digitalWrite(LED_PIN, LED_STATE);
      xTimerStart(state_timer, 0);
    } else {
      digitalWrite(LED_PIN, false);
      xTimerStop(state_timer, 0);
      xTimerStop(blink_timer, 0);
    }
  }
}