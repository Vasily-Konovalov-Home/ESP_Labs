#include <WiFi.h>
#include <time.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

const char* ssid = "Vasy";
const char* password = "REUhzxP1";

const char* ntpServerPrimary = "pool.ntp.org";
const char* ntpServerBackup = "time.google.com";
const long gmtOffset_sec = 7 * 3600;
const int daylightOffset_sec = 0;

#define TFT_CS 5     // Chip Select
#define TFT_RST 4    // Reset
#define TFT_DC 2     // Data/Command
#define TFT_MOSI 23  // Master Out Slave In
#define TFT_SCLK 18  // SPI Clock

#define POT_PIN 33

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);

#define BLACK 0x0000
#define BLUE 0x001F
#define RED 0xF800
#define GREEN 0x07E0
#define CYAN 0x07FF
#define MAGENTA 0xF81F
#define YELLOW 0xFFE0
#define WHITE 0xFFFF
#define ORANGE 0xFD20
#define GRAY 0x8410

int centerLCDX(String text);
int centerLCDX(const char* text);
void displayDateTime();
void drawPotGraph();
void printAd();

struct tm timeinfoNow;
struct tm timeinfoOld;

char dateStr[20];
String infoStr;

#define GRAPH_Y_START 82
#define GRAPH_Y_END 238
#define GRAPH_HEIGHT (GRAPH_Y_END - GRAPH_Y_START)
#define GRAPH_POINTS 200

int graphValues[GRAPH_POINTS]{ GRAPH_HEIGHT / 2 };
int graphIndex = GRAPH_POINTS - 1;
int lastPotValue = 0;

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(POT_PIN, INPUT);

  Serial.println("Инициализация дисплея...");
  tft.init(240, 240, SPI_MODE3);
  tft.setRotation(2);
  tft.fillScreen(BLACK);

  infoStr = "WiFi...";
  tft.setTextColor(WHITE, BLACK);
  tft.setTextSize(2);
  tft.setCursor(centerLCDX(infoStr), 120);
  tft.println(infoStr);
  Serial.println("Подключение к WiFi");
  WiFi.begin(ssid, password);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi подключен!");
    Serial.print("IP адрес: ");
    Serial.println(WiFi.localIP());

    infoStr = "Get Time...";
    tft.fillScreen(BLACK);
    tft.setCursor(centerLCDX(infoStr), 120);
    tft.println(infoStr);

    configTime(gmtOffset_sec, daylightOffset_sec, ntpServerPrimary, ntpServerBackup);
    Serial.println("Получаем время с NTP сервера...");

    time_t now = time(nullptr);
    while (now < 100000) {
      delay(500);
      Serial.print(".");
      now = time(nullptr);
    }

    tft.fillScreen(BLACK);
    Serial.println("\nВремя получено!");

    displayDateTime();

    initGraph();

  } else {
    infoStr = "WiFi EROR";
    Serial.println("\nНе удалось подключиться к WiFi");
    tft.fillScreen(BLACK);
    tft.setTextColor(RED, BLACK);
    tft.setCursor(centerLCDX(infoStr), 110);
    tft.println(infoStr);
  }
}

void loop() {
  static unsigned long lastUpdate = 0;
  static unsigned long lastGraphUpdate = 0;

  if (millis() - lastUpdate >= 1000) {
    displayDateTime();
    lastUpdate = millis();
    printAd();
  }

  if (millis() - lastGraphUpdate >= 100) {
    drawPotGraph();
    lastGraphUpdate = millis();
  }
}

int centerLCDX(String text) {
  int16_t x1, y1;
  uint16_t w, h;

  tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);

  return (tft.width() - w) / 2;
}

int centerLCDX(const char* text) {
  int16_t x1, y1;
  uint16_t w, h;

  tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);

  return (tft.width() - w) / 2;
}

void displayDateTime() {
  if (!getLocalTime(&timeinfoNow)) {
    infoStr = "Time EROR";
    tft.fillScreen(BLACK);
    tft.setTextColor(RED, BLACK);
    tft.setCursor(centerLCDX(infoStr), 120);
    tft.println(infoStr);
    return;
  }

  strftime(dateStr, sizeof(dateStr), "%d.%m.%Y", &timeinfoNow);

  if (timeinfoNow.tm_mday != timeinfoOld.tm_mday) {
    timeinfoOld = timeinfoNow;
    tft.fillRect(0, 0, 240, 50, BLACK);
    tft.drawRect(5, 5, 230, 40, BLUE);

    tft.setTextColor(WHITE, BLACK);
    tft.setTextSize(3);
    tft.setCursor(centerLCDX(dateStr), 15);
    tft.print(dateStr);
  }
}

void initGraph() {
  tft.drawRect(0, GRAPH_Y_START - 2, 240, GRAPH_HEIGHT + 4, WHITE);
}

void drawPotGraph() {
  int potValue = analogRead(POT_PIN);

  int graphHeight = map(potValue, 0, 4095, 0, GRAPH_HEIGHT);

  graphHeight = GRAPH_HEIGHT - graphHeight;

  for (int i = 0; i < GRAPH_POINTS - 1; i++) {
    graphValues[i] = graphValues[i + 1];
  }

  graphValues[GRAPH_POINTS - 1] = graphHeight;

  tft.fillRect(1, GRAPH_Y_START, 238, GRAPH_HEIGHT+1, BLACK);

  for (int x = 0; x < GRAPH_POINTS - 1; x++) {
    int x1 = map(x, 0, GRAPH_POINTS - 1, 2, 238);
    int x2 = map(x + 1, 0, GRAPH_POINTS - 1, 2, 238);

    int y1 = GRAPH_Y_START + graphValues[x];
    int y2 = GRAPH_Y_START + graphValues[x + 1];

    y1 = constrain(y1, GRAPH_Y_START, GRAPH_Y_END);
    y2 = constrain(y2, GRAPH_Y_START, GRAPH_Y_END);

    tft.drawLine(x1, y1, x2, y2, GREEN);
  }

  if (abs(potValue - lastPotValue) > 20) {
    Serial.print("Потенциометр: ");
    Serial.print(potValue);
    Serial.print(" -> Уровень: ");
    Serial.println(GRAPH_HEIGHT - graphHeight);
    lastPotValue = potValue;
  }
}

void printAd() {
  if (Serial.available() > 0) {
    Serial.println("Сообщение получено");
    String Ad = Serial.readStringUntil('\n');
    tft.setTextColor(ORANGE, BLACK);
    tft.setTextSize(2);
    tft.setCursor(centerLCDX(Ad), 55);
    tft.print(Ad);
    Serial.println("Сообщение выведено");
  }
}