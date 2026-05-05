// Библиотеки (из примера AsyncMQTT_ESP32.h)
#include <WiFi.h>

extern "C" {
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
}
#include <AsyncMQTT_ESP32.h>

#define BUTTON_DONE

// #define MQTT и WiFi
#define MQTT_HOST "88.204.56.186"
#define MQTT_PORT 1883

#define WIFI_SSID "VASILYKONOVALOV"
#define WIFI_PASSWORD "REUhzxP1"

// Топики
const char* command_topic = "esp1/command";  // топик для передачи команд
const char* status_topic = "esp1/status";    // топик для отправки статуса ESP1 (подключился)

AsyncMqttClient mqttClient;
TimerHandle_t mqttReconnectTimer;
TimerHandle_t wifiReconnectTimer;

const int bootButtonPin = 0;
bool lastButtonState = HIGH;
bool currentButtonState;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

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
      connectToMqtt();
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

  uint16_t packetIdPubState = mqttClient.publish(status_topic, 1, false, "ESP_1 connect");
  printSeparationLine();
  Serial.print("Publishing at QoS 1, packetId: ");
  Serial.println(packetIdPubState);
}

void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
  (void)reason;  // Не обрабатываем

  printSeparationLine();
  Serial.println("Disconnected from MQTT.");

  if (WiFi.isConnected()) {
    xTimerStart(mqttReconnectTimer, 0);
  }
}

void setup() {
  Serial.begin(115200);

  while (!Serial && millis() < 5000)
    ;

  delay(500);

  Serial.println("ESP1 ON");

  // BOOT-кнопка как вход
  pinMode(bootButtonPin, INPUT);

  mqttReconnectTimer = xTimerCreate("mqttTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0,
                                    reinterpret_cast<TimerCallbackFunction_t>(connectToMqtt));
  wifiReconnectTimer = xTimerCreate("wifiTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0,
                                    reinterpret_cast<TimerCallbackFunction_t>(connectToWifi));

  WiFi.onEvent(WiFiEvent);

  mqttClient.onConnect(onMqttConnect);
  mqttClient.onDisconnect(onMqttDisconnect);

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);

  connectToWifi();
}

bool command_ESP2 = false;

void loop() {
  int reading = digitalRead(bootButtonPin);

  if (reading != lastButtonState) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > debounceDelay) {
    if (reading != currentButtonState) {
      currentButtonState = reading;

      // Если кнопка нажата (LOW)
      if (currentButtonState == LOW) {
        printSeparationLine();
        Serial.println("Button pressed!");

        if (command_ESP2) {
          uint16_t packetIdPubState = mqttClient.publish(command_topic, 1, true, "OFF");
          printSeparationLine();
          Serial.print("ESP2 OFF\nPublishing at QoS 1, packetId: ");
          Serial.println(packetIdPubState);
        } else {
          uint16_t packetIdPubState = mqttClient.publish(command_topic, 1, true, "ON");
          printSeparationLine();
          Serial.print("ESP2 ON\nPublishing at QoS 1, packetId: ");
          Serial.println(packetIdPubState);
        }
        command_ESP2 = !command_ESP2;
      }
    }
  }

  lastButtonState = reading;
}
