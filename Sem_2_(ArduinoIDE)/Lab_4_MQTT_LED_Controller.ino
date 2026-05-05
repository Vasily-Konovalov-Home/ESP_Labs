#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include <WiFi.h>
#include <PubSubClient.h>

#define LED_PIN 23 //Диод на пине №23

const char* ssid = "VASILYKONOVALOV";
const char* password = "REUhzxP1";

// Настройки MQTT брокера
const char* mqtt_server = "88.204.56.186";
const int mqtt_port = 1883;

// Названия топиков
const char* topic_state = "myhome/esp32/state";      // Для отправки статуса
const char* topic_command = "myhome/esp32/command";  // Для получения команд

// Создаем объекты для работы с сетью и MQTT
WiFiClient espClient;
PubSubClient client(espClient);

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
  10*1000,  //STATE_ON
  30*1000, //STATE_BLINK_50
  30*1000,  //STATE_BLINK_10
  10*1000 //STATE_OFF
};

//Массив для таймера скважности
unsigned int BLINK_TIME[3]{
  5*1000, //5 секунд (50% скважности от 10 секунд)
  1*1000,  //1 секунда (10% скважности от 10 секунд)
  9*1000  // 9 секунд (длительность паузы для 10% скважности)
};

//Глобальные переменные
STATE current_state;  //Текущее состояние
TimerHandle_t state_timer;  //Таймер состояния
TimerHandle_t blink_timer;  //Таймер моргания
bool LED_STATE;  //Переменная состояния диода

// Функция подключения к Wi-Fi
void setup_wifi() {
  delay(10);
  Serial.println();
  Serial.print("Connecting to ");
  Serial.println(ssid);

  WiFi.begin(ssid, password);
  
  // Ждем подключения
  unsigned long startTime = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startTime < 20000) {
    Serial.print(".");
    vTaskDelay(pdMS_TO_TICKS(500));
  }

  Serial.println("\nWiFi connected");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
}

//Инициализациия Таймера Состояний
void initStateTimer (){
  state_timer = xTimerCreate(
    "State Timer",
    pdMS_TO_TICKS(STATE_TIME[current_state]),
    pdFALSE,
    (void*)0,
    callStateTimer
  );
}

//Инициализация Таймера Мерцания
void initBlinkTimer(){
  blink_timer = xTimerCreate(
    "Blink Timer",
    pdMS_TO_TICKS(BLINK_TIME[0]),
    pdFALSE,
    (void*)1,
    callBlinkTimer
  );
} 

// Функция обработки входящих MQTT сообщений
void callMQTT(char* topic, byte* payload, unsigned int length) {
  Serial.print("Message received [");
  Serial.print(topic);
  Serial.print("]: ");
  
  // Преобразуем payload в строку
  String message = "";
  for (int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  Serial.println(message);

  // Обработка команд из топика myhome/esp32/command
  if (String(topic) == topic_command) {
    
    if (message == "STATE_ON") {
      Serial.println("Command: STATE_ON");
      xTimerStop(blink_timer,0);
      //устанавливаем предыдущее состояние (STATE_OFF),
      current_state = STATE_OFF;
      stateUpdate(); // Переключает STATE_OFF -> STATE_ON
      xTimerChangePeriod(state_timer, pdMS_TO_TICKS(STATE_TIME[int(current_state)]), 0);
    }
    else if (message == "STATE_BLINK_50") {
      Serial.println("Command: STATE_BLINK_50");
      xTimerStop(blink_timer,0);
      // Устанавливаем предыдущее состояние (STATE_ON),
      current_state = STATE_ON;
      stateUpdate(); // Переключает STATE_ON -> STATE_BLINK_50
      xTimerChangePeriod(state_timer, pdMS_TO_TICKS(STATE_TIME[int(current_state)]), 0);
    }
    else if (message == "STATE_BLINK_10") {
      Serial.println("Command: STATE_BLINK_10");
      xTimerStop(blink_timer,0);
      // Устанавливаем предыдущее состояние (STATE_BLINK_50),
      current_state = STATE_BLINK_50;
      stateUpdate(); // Переключает STATE_BLINK_50 -> STATE_BLINK_10
      xTimerChangePeriod(state_timer, pdMS_TO_TICKS(STATE_TIME[int(current_state)]), 0);
    }
    else if (message == "STATE_OFF") {
      Serial.println("Command: STATE_OFF");
      xTimerStop(blink_timer,0);
      // Устанавливаем предыдущее состояние (STATE_BLINK_10),
      current_state = STATE_BLINK_10;
      stateUpdate(); // Переключает STATE_BLINK_10 -> STATE_OFF
      xTimerChangePeriod(state_timer, pdMS_TO_TICKS(STATE_TIME[int(current_state)]), 0);
    }
    else if (message == "NEXT") {
      Serial.println("Command: NEXT");
      // Просто переходим к следующему состоянию по циклу
      stateUpdate();
    }
  }
}

//Коллбек для Таймера Мерцания
void callBlinkTimer(TimerHandle_t xTimer){
  LED_STATE = !LED_STATE;
  digitalWrite(LED_PIN, LED_STATE);
  
  // Меняем период в зависимости от фазы и состояния
  if(current_state == STATE_BLINK_50) {
    if(LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0); // 5 сек горит
      
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0); // 5 сек не горит
      
    }
  } else if(current_state == STATE_BLINK_10) {
    if(LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0); // 1 сек горит
      
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[2]), 0); // 9 сек не горит
      
    }
  }
}

// Функция переподключения к MQTT брокеру
void reconnect() {
  // Цикл до успешного подключения
  while (!client.connected()) {
    Serial.print("Attempting MQTT connection...");
    
    // Пытаемся подключиться с уникальным Client ID
    if (client.connect("ESP32Client")) {
      Serial.println("connected");
      
      // Подписываемся на топик команд после успешного подключения
      client.subscribe(topic_command);
      Serial.print("Subscribed to: ");
      Serial.println(topic_command);
      
      // Публикуем сообщение о успешном подключении
      client.publish(topic_state, "ESP32 connected!");
    
      
    } else {
      // Если подключение не удалось, выводим ошибку и ждем 5 секунд
      Serial.print("failed, rc=");
      Serial.print(client.state());
      Serial.println(" try again in 5 seconds");
      
      // Ждем 5 секунд перед следующей попыткой
      vTaskDelay(pdMS_TO_TICKS(5000));
    }
  }
}

//Коллбек для Таймера Состояния
void callStateTimer(TimerHandle_t xTimer){
  stateUpdate();
  xTimerChangePeriod(state_timer,pdMS_TO_TICKS(STATE_TIME[current_state]),0);
}

// Функция изменения состояния
void stateUpdate(){
  current_state = (STATE)((current_state + 1) % NUMBER_OF_STATE);

  switch (current_state){
    case STATE_ON:  
      LED_STATE = true;
      digitalWrite(LED_PIN,LED_STATE);
      Serial.println("STATE_ON");
      
      client.publish(topic_state, "STATE_ON");  // Публикуем статус
    break;
    case STATE_BLINK_50:
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      
      xTimerChangePeriod(blink_timer,pdMS_TO_TICKS(BLINK_TIME[0]),0);
      xTimerStart(blink_timer,0);
      Serial.println("STATE_BLINK_50%");
      client.publish(topic_state, "STATE_BLINK_50");  // Публикуем статус
    break;
    case STATE_BLINK_10:
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      
      xTimerStop(blink_timer,0);
      xTimerChangePeriod(blink_timer,pdMS_TO_TICKS(BLINK_TIME[1]),0);
      xTimerStart(blink_timer,0);
      Serial.println("STATE_BLINK_10%");
      client.publish(topic_state, "STATE_BLINK_10");  // Публикуем статус
    break;
    case STATE_OFF:
      xTimerStop(blink_timer,0);
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      Serial.println("STATE_OFF");
      
      client.publish(topic_state, "STATE_OFF");  // Публикуем статус
    break;
  }
}

void setup() {
  // Инициализация Serial порта
  Serial.begin(115200);
  
  // Настройка пина светодиода
  pinMode(LED_PIN, OUTPUT);

  // Инициализация таймеров из Лабы 1
  initStateTimer();
  initBlinkTimer();

  // Подключаемся к Wi-Fi
  setup_wifi();
  
  // Настраиваем MQTT клиент
  client.setServer(mqtt_server, mqtt_port);  // Указываем сервер и порт
  client.setCallback(callMQTT);              // Устанавливаем функцию обработки сообщений
  
  Serial.println("\nReady for MQTT communication\n");
  reconnect();

  vTaskDelay(pdMS_TO_TICKS(5000));

  current_state = STATE_OFF;
  stateUpdate();
  digitalWrite(LED_PIN, LED_STATE);
  xTimerStart(state_timer, 0);
}

void loop() {
  // Проверяем подключение к MQTT брокеру
  if (!client.connected()) {
    reconnect();  // Переподключаемся если соединение потеряно
  }
  
  // Обрабатываем MQTT сообщения
  client.loop();
}
