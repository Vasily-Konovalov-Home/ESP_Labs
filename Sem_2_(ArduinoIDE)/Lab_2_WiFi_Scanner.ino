#include <WiFi.h>
#include <WiFiClient.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"

// Константы
const char* HTTP_HOST = "ya.ru";
const char* PATH = "/";

// Глобальные переменные
int countNetwork = 0;
String MySSID;
String Password;
String readSerial;

// Таймер сканирования
TimerHandle_t scanTimer;

// Преобразование типа шифрования в строку
String encryptionTypeToString(wifi_auth_mode_t auth) {
  switch (auth) {
    case WIFI_AUTH_OPEN: return "OPEN";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA_PSK";
    case WIFI_AUTH_WPA2_PSK: return "WPA2_PSK";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2_PSK";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2_ENTERPRISE";
    case WIFI_AUTH_WPA3_PSK: return "WPA3_PSK";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3_PSK";
    default: return "UNKNOWN";
  }
}

// Функция сканирования WiFi
void ScanWiFiCallback(TimerHandle_t xTimer) {
  Serial.println("Scanning WiFi...");
  countNetwork = WiFi.scanNetworks();

  Serial.printf("Found %i networks\n", countNetwork);
  Serial.printf("%-3s | %-25s | %-5s | %-15s | %-17s | %-3s\n",
                "No.", "SSID", "RSSI", "Auth", "BSSID", "Ch");

  for (int i = 0; i < countNetwork; i++) {
    Serial.printf("%-3d | %-25s | %-5d | %-15s | %-17s | %-3d\n",
                  i,
                  WiFi.SSID(i).c_str(),
                  WiFi.RSSI(i),
                  encryptionTypeToString(WiFi.encryptionType(i)).c_str(),
                  WiFi.BSSIDstr(i).c_str(),
                  WiFi.channel(i));
  }
  Serial.println("Enter network number to connect");

  // Останавливаем таймер после одного сканирования
  xTimerStop(scanTimer, 0);
}

// Задача для обработки Serial
void TaskSerial(void *pvParameters) {
  while (1) {
    if (Serial.available()) {
      readSerial = Serial.readStringUntil('\n');
      readSerial.trim();

      // --- Команда запуска сканирования ---
      if (readSerial.equalsIgnoreCase("scan")) {
        xTimerStart(scanTimer, 0);
      } 
      // --- Выбор сети ---
      else if (MySSID == "") {
        int iNet = readSerial.toInt();
        if (iNet >= 0 && iNet < countNetwork) {
          MySSID = WiFi.SSID(iNet);
          Serial.println("Enter password");
        } else {
          Serial.println("Wrong number, try again");
        }
      } 
      // --- Ввод пароля ---
      else if (Password == "") {
        Password = readSerial;
        Serial.println("Password saved. Connecting...");
        WiFi.begin(MySSID.c_str(), Password.c_str());
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50)); // yield
  }
}

// Задача подключения к WiFi и HTTP
void TaskWiFiConnect(void *pvParameters) {
  while (1) {
    if (WiFi.status() == WL_CONNECTED && MySSID != "") {
      Serial.println("WiFi connected!");
      Serial.print("IP: ");
      Serial.println(WiFi.localIP());

      // HTTP GET
      WiFiClient client;
      if (!client.connect(HTTP_HOST, 80)) {
        Serial.println("Failed to connect to server");
      } else {
        client.print(String("GET ") + PATH + " HTTP/1.1\r\n" +
                     "Host: " + HTTP_HOST + "\r\n" +
                     "Connection: close\r\n\r\n");
        Serial.println("HTTP request sent. Reading response:");

        while (client.connected() || client.available()) {
          if (client.available()) {
            Serial.println(client.readStringUntil('\n'));
          }
          vTaskDelay(pdMS_TO_TICKS(10)); // yield
        }
        Serial.println("Connection closed.");
      }

      // Сброс для новой попытки
      MySSID = "";
      Password = "";
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("Коновалов В.А. Лабораторная №2");
  Serial.println("Type 'scan' to start scanning networks.");

  // Создаем таймер сканирования, но не запускаем
  scanTimer = xTimerCreate("ScanTimer", pdMS_TO_TICKS(100), pdFALSE, (void *)0, ScanWiFiCallback);

  // Создаем задачи
  xTaskCreate(TaskSerial, "SerialTask", 4096, NULL, 1, NULL);
  xTaskCreate(TaskWiFiConnect, "WiFiConnectTask", 8192, NULL, 1, NULL);
}

void loop() {}
