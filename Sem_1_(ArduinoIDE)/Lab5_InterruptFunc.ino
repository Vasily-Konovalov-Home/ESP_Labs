#define PIN_BUTTON 0
#define PIN_LED 2
#define PIN_DAC_WRITE 25
#define PIN_ADC_READ 33

#define ADC_MAX 4095
#define DAC_MAX 255

volatile int val_dac_write = 0;
int val_adc_read = 0;

void InterruptFunc() {
  Serial.println("Кнопка нажата!");
  val_dac_write = 0;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED, OUTPUT);

  attachInterrupt(PIN_BUTTON, InterruptFunc, RISING);
}

void loop() {

  dacWrite(PIN_DAC_WRITE, val_dac_write);
  val_dac_write = (val_adc_read < (ADC_MAX)) ? (val_dac_write + 5) : (0);

  dacWrite(PIN_DAC_WRITE, val_dac_write);
  val_adc_read = analogRead(PIN_ADC_READ);

  digitalWrite(PIN_LED, HIGH);
  delay(val_adc_read);
  digitalWrite(PIN_LED, LOW);
  delay(val_adc_read);
  
  Serial.printf("|\t%i\t|\t%i\t|\n", val_dac_write, val_adc_read);
  Serial.printf("|\t%i%%\t|\t%i%%\t|\n", (val_dac_write * 100) / DAC_MAX,
                (val_adc_read * 100) / ADC_MAX);
  Serial.println("---------------------------------");
}
