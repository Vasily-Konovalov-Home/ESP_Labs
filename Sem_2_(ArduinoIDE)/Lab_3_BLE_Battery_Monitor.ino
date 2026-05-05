#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "BLEDevice.h"
#include "BLEServer.h"
#include "BLE2902.h"

// UUID для сервисов и характеристик
#define BATTERY_SERVICE_UUID "180F"           // Стандартный UUID для Battery Service
#define BATTERY_LEVEL_UUID   "2A19"           // Стандартный UUID для Battery Level
#define CUSTOM_SERVICE_UUID  "10000000-0000-0000-0000-000000000000"  // Наш кастомный сервис
#define CYCLE_COUNT_UUID     "10000000-0000-0000-0000-000000000001"  // Счетчик циклов
#define LOOP_STATE_UUID      "10000000-0000-0000-0000-000000000002"  // Состояние диода

#define LED_PIN 23 //-----Диод на пине №23

//-----Перечисление состояний
typedef enum {
STATE_ON,
STATE_BLINK_50,
STATE_BLINK_10,
STATE_OFF,
NUMBER_OF_STATE
} STATE;

//-----Массив таймера состояний, каждому состоянию выше соответствует элемент таймера
unsigned int STATE_TIME[4]{
  10*1000,  //-----STATE_ON
  30*1000, //-----STATE_BLINK_50
  30*1000,  //-----STATE_BLINK_10
  10*1000 //-----STATE_OFF
};

//----------Массив для таймера скважности
unsigned int BLINK_TIME[3]{
  5*1000, //-----5 секунд (50% скважности от 10 секунд)
  1*1000,  //-----1 секунда (10% скважности от 10 секунд)
  9*1000  //----- 9 секунд (длительность паузы для 10% скважности)
};

//-----Глобальные переменные
STATE current_state;  //-----Текущее состояние
TimerHandle_t state_timer;  //-----Таймер состояния
TimerHandle_t blink_timer;  //-----Таймер моргания
bool LED_STATE;  //-----Переменная состояния диода

// Новые переменные для Лаб_3
TimerHandle_t battery_timer;  // Таймер для уменьшения заряда батареи
uint8_t battery_level = 100; // Уровень заряда батареи (0-100%)
uint32_t cycle_count = -1;  // Счетчик циклов работы светодиода
String state = "OFF";
// BLE переменные
BLEServer* pServer = NULL;
BLECharacteristic* pBatteryCharacteristic = NULL;
BLECharacteristic* pCycleCharacteristic = NULL;
BLECharacteristic* pLedStateCharacteristic = NULL;
bool device_connected = false;

// Callback для обработки событий подключения/отключения
class MyServerCallbacks: public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) {
      device_connected = true;
      Serial.println("Device connected");
    }

    void onDisconnect(BLEServer* pServer) {
      device_connected = false;
      Serial.println("Device disconnected");
      // Перезапускаем advertising для возможности повторного подключения
      BLEDevice::startAdvertising();
      Serial.println("Advertising restarted");
    }
};

// Функция инициализации BLE
void initBLE() {
  // Инициализируем BLE устройство с именем
  BLEDevice::init("ESP32_Lab_3");
  Serial.println("BLE device initialized");

  // Создаем BLE сервер
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());
  Serial.println("BLE server created");

  // Создаем Battery Service
  BLEService *pBatteryService = pServer->createService(BATTERY_SERVICE_UUID);
  
  // Создаем характеристику уровня заряда батареи
  pBatteryCharacteristic = pBatteryService->createCharacteristic(
                      BATTERY_LEVEL_UUID,
                      BLECharacteristic::PROPERTY_READ |
                      BLECharacteristic::PROPERTY_NOTIFY
                    );
  Serial.println("Battery Service created");

  // Создаем кастомный сервис для наших данных
  BLEService *pCustomService = pServer->createService(CUSTOM_SERVICE_UUID);
  
  // Создаем характеристику для счетчика циклов
  pCycleCharacteristic = pCustomService->createCharacteristic(
                      CYCLE_COUNT_UUID,
                      BLECharacteristic::PROPERTY_READ |
                      BLECharacteristic::PROPERTY_NOTIFY
                    );
  pCycleCharacteristic->addDescriptor(new BLE2902());                  

  // Создаем характеристику для состояния диода
  pLedStateCharacteristic = pCustomService->createCharacteristic(
                      LOOP_STATE_UUID,
                      BLECharacteristic::PROPERTY_READ |
                      BLECharacteristic::PROPERTY_NOTIFY
                    );
  pLedStateCharacteristic->addDescriptor(new BLE2902());
  Serial.println("Custom Service created");

  // Запускаем сервисы
  pBatteryService->start();
  pCustomService->start();
  Serial.println("Services started");

  // Начинаем advertising
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(BATTERY_SERVICE_UUID);
  pAdvertising->addServiceUUID(CUSTOM_SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  
  Serial.println("BLE advertising started");
  Serial.println("Device name: ESP32_Lab_3");
  Serial.println("Waiting for connections...");
}

// Имитация полной разрядки устройства
void battery_level_0()
{
  // Останавливаем все таймеры
  xTimerStop(state_timer, 0);
  xTimerStop(blink_timer, 0);
  xTimerStop(battery_timer, 0);

  // Останавливаем advertising
  BLEDevice::stopAdvertising();
    
  // Деинициализируем BLE
  BLEDevice::deinit();

  digitalWrite(LED_PIN, LOW);
  state = "BATTERY_DEAD";
  
  Serial.println("Device shut down");
}

//  Коллбек для таймера батареи
void callBatteryTimer(TimerHandle_t xTimer) {
  if (battery_level > 0) {
    battery_level--;
    
    // Обновляем BLE характеристику уровня заряда
    if (pBatteryCharacteristic != NULL) {
      pBatteryCharacteristic->setValue(battery_level);
      if (device_connected) {
        pBatteryCharacteristic->notify();
      }
      Serial.print("Battery level: ");
      Serial.println(battery_level);
    }
  }
  else {
    battery_level_0();
  }
}

// Инициализация таймера батареи
void initBatteryTimer() {
  battery_timer = xTimerCreate(
    "Battery Timer",
    pdMS_TO_TICKS(10000),  
    pdTRUE,                 
    (void*)2,
    callBatteryTimer
  );
}

//-----Инициализациия Таймера Состояний
void initStateTimer (){
  state_timer = xTimerCreate(
    "State Timer",
    pdMS_TO_TICKS(STATE_TIME[current_state]),
    pdFALSE,
    (void*)0,
    callStateTimer
  );
}

//-----Инициализация Таймера Мерцания
void initBlinkTimer(){
  blink_timer = xTimerCreate(
    "Blink Timer",
    pdMS_TO_TICKS(BLINK_TIME[0]),
    pdFALSE,
    (void*)1,
    callBlinkTimer
  );
} 

//-----Коллбек для Таймера Мерцания
void callBlinkTimer(TimerHandle_t xTimer){
  LED_STATE = !LED_STATE;
  digitalWrite(LED_PIN, LED_STATE);
  
  //----- Меняем период в зависимости от фазы и состояния
  if(current_state == STATE_BLINK_50) {
    if(LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0); //----- 5 сек горит
      Serial.println("LED_ON");
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0); //----- 5 сек не горит
      Serial.println("LED_OFF");
    }
  } else if(current_state == STATE_BLINK_10) {
    if(LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0); //----- 1 сек горит
      Serial.println("LED_ON");
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[2]), 0); //----- 9 сек не горит
      Serial.println("LED_OFF");
    }
  }
}

//-----Коллбек для Таймера Состояния
void callStateTimer(TimerHandle_t xTimer){
  stateUpdate();
  xTimerChangePeriod(state_timer,pdMS_TO_TICKS(STATE_TIME[current_state]),0);
}

//Функция изменения состояния
void stateUpdate(){
  current_state = (STATE)((current_state + 1) % NUMBER_OF_STATE);

  // Увеличиваем счетчик циклов при завершении полного цикла
  if (current_state == STATE_ON) {
    cycle_count++;
    
  // Обновляем BLE характеристику счетчика циклов
    if (pCycleCharacteristic != NULL) {
      pCycleCharacteristic->setValue((uint32_t)cycle_count);
      if (device_connected) {
        pCycleCharacteristic->notify();
      }
      Serial.print("Cycle count: ");
      Serial.println(cycle_count);
    }
  }

  switch (current_state){
    case STATE_ON:  
      LED_STATE = true;
      digitalWrite(LED_PIN,LED_STATE);
      state = "ON";
      Serial.println("STATE_ON");
      Serial.println("LED_ON");
    break;
    case STATE_BLINK_50:
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      state = "BLINK_50%";
      Serial.println("LED_OFF");
      xTimerChangePeriod(blink_timer,pdMS_TO_TICKS(BLINK_TIME[0]),0);
      xTimerStart(blink_timer,0);
      Serial.println("STATE_BLINK_50%");
    break;
    case STATE_BLINK_10:
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      state = "BLINK_10%";
      Serial.println("LED_OFF");
      xTimerStop(blink_timer,0);
      xTimerChangePeriod(blink_timer,pdMS_TO_TICKS(BLINK_TIME[1]),0);
      xTimerStart(blink_timer,0);
      Serial.println("STATE_BLINK_10%");
    break;
    case STATE_OFF:
      xTimerStop(blink_timer,0);
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      state = "OFF";
      Serial.println("STATE_OFF");
      Serial.println("LED_OFF");
    break;
  }

  // Обновляем BLE характеристику состояния светодиода
  if (pLedStateCharacteristic != NULL) {
    pLedStateCharacteristic->setValue(state.c_str());
    if (device_connected) {
      pLedStateCharacteristic->notify();
    }
    Serial.print("LED state: ");
    Serial.println(state);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN,OUTPUT);

  // Инициализируем BLE
  initBLE();

  initStateTimer();
  initBlinkTimer();

  // Инициализируем таймер батареи
  initBatteryTimer();

  delay(5000);  //-----Чтобы успеть открыть Serial

  current_state = STATE_OFF;
  stateUpdate();
  digitalWrite(LED_PIN,LED_STATE);
  xTimerStart(state_timer,0);
  xTimerStart(battery_timer, 0);

  // Устанавливаем начальные значения BLE характеристик
  if (pBatteryCharacteristic != NULL) {
    pBatteryCharacteristic->setValue(&battery_level, 1);
  }
  if (pCycleCharacteristic != NULL) {
    pCycleCharacteristic->setValue((uint32_t)cycle_count);
  }
  if (pLedStateCharacteristic != NULL) {
    pLedStateCharacteristic->setValue(state.c_str());
  }

  Serial.println("System initialized");
  Serial.println("Device name: ESP32_Lab_3");
  Serial.println("Waiting for BLE connections...");
}

void loop() {}