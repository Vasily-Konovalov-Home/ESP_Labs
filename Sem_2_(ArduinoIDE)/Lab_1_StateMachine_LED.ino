#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"

#define LED_PIN 23 //Диод на пине №23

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

//Коллбек для Таймера Мерцания
void callBlinkTimer(TimerHandle_t xTimer){
  LED_STATE = !LED_STATE;
  digitalWrite(LED_PIN, LED_STATE);
  
  // Меняем период в зависимости от фазы и состояния
  if(current_state == STATE_BLINK_50) {
    if(LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0); // 5 сек горит
      Serial.println("LED_ON");
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[0]), 0); // 5 сек не горит
      Serial.println("LED_OFF");
    }
  } else if(current_state == STATE_BLINK_10) {
    if(LED_STATE) {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[1]), 0); // 1 сек горит
      Serial.println("LED_ON");
    } else {
      xTimerChangePeriod(blink_timer, pdMS_TO_TICKS(BLINK_TIME[2]), 0); // 9 сек не горит
      Serial.println("LED_OFF");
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
      Serial.println("LED_ON");
    break;
    case STATE_BLINK_50:
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
      Serial.println("LED_OFF");
      xTimerChangePeriod(blink_timer,pdMS_TO_TICKS(BLINK_TIME[0]),0);
      xTimerStart(blink_timer,0);
      Serial.println("STATE_BLINK_50%");
    break;
    case STATE_BLINK_10:
      LED_STATE = false;
      digitalWrite(LED_PIN,LED_STATE);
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
      Serial.println("STATE_OFF");
      Serial.println("LED_OFF");
    break;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN,OUTPUT);

  initStateTimer();
  initBlinkTimer();

  delay(2000);  //Чтобы успеть открыть Serial

  current_state = STATE_OFF;
  stateUpdate();
  digitalWrite(LED_PIN,LED_STATE);
  xTimerStart(state_timer,0);
}

void loop() {}
