
#include <Arduino.h>
// Bibliotecas do kernel FreeRTOS
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

// ---------- Pinos ----------
#define PIN_POT    34   // ADC1_6, só entrada
#define PIN_LED    18   // PWM
#define PIN_BUZZER 19
#define PIN_BTN    4    // com INPUT_PULLUP

// ---------- PWM ----------
#define PWM_FREQ 5000
#define PWM_RES  10     // 10 bits: 0..1023

// ---------- Objetos FreeRTOS ----------
QueueHandle_t     filaPot;
SemaphoreHandle_t mutexSerial;
TaskHandle_t      taskAtuadorHandle = NULL;

// ---------- Interrupção do botão ----------
void IRAM_ATTR isrBotao() {
  static uint32_t ultimo = 0;
  uint32_t agora = millis();
  if (agora - ultimo > 200) {                    // debounce simples
    ultimo = agora;
    BaseType_t acordar = pdFALSE;
    vTaskNotifyGiveFromISR(taskAtuadorHandle, &acordar);
    if (acordar) portYIELD_FROM_ISR();
  }
}

// ---------- Task 1: leitura do sensor (core 0, prioridade alta) ----------
void vTaskSensor(void *pv) {
  TickType_t ultimaAcordada = xTaskGetTickCount();
  while (1) {
    int leitura = analogRead(PIN_POT);           // 0..4095
    xQueueSend(filaPot, &leitura, 0);            // não bloqueia se a fila estiver cheia
    vTaskDelayUntil(&ultimaAcordada, pdMS_TO_TICKS(20));   // período fixo de 20 ms
  }
}

// ---------- Task 2: atuador (core 1, prioridade menor) ----------
void vTaskAtuador(void *pv) {
  int leitura;
  bool buzzerHabilitado = true;
  uint32_t contador = 0;

  while (1) {
    // Se o botão foi pressionado, alterna o estado do buzzer
    if (ulTaskNotifyTake(pdTRUE, 0) > 0) {
      buzzerHabilitado = !buzzerHabilitado;
      if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
        Serial.printf("[Core %d] Buzzer %s\n", xPortGetCoreID(),
                      buzzerHabilitado ? "HABILITADO" : "DESABILITADO");
        xSemaphoreGive(mutexSerial);
      }
    }

    // Espera um dado da fila (até 100 ms)
    if (xQueueReceive(filaPot, &leitura, pdMS_TO_TICKS(100)) == pdTRUE) {
      int duty = map(leitura, 0, 4095, 0, 1023);
      ledcWrite(PIN_LED, duty);

      bool alarme = (leitura > 3700) && buzzerHabilitado;   // ~90%
      digitalWrite(PIN_BUZZER, alarme);

      // Imprime só a cada 25 leituras (~0,5 s) para não poluir a Serial
      if (++contador % 25 == 0) {
        if (xSemaphoreTake(mutexSerial, portMAX_DELAY) == pdTRUE) {
          Serial.printf("[Core %d] ADC=%d  duty=%d  alarme=%d\n",
                        xPortGetCoreID(), leitura, duty, alarme);
          xSemaphoreGive(mutexSerial);
        }
      }
    }
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_BTN, INPUT_PULLUP);
  analogReadResolution(12);

  // Core Arduino-ESP32 3.x:
  ledcAttach(PIN_LED, PWM_FREQ, PWM_RES);
  // Core 2.x, use no lugar:
  //   ledcSetup(0, PWM_FREQ, PWM_RES); ledcAttachPin(PIN_LED, 0); e ledcWrite(0, duty);

  filaPot     = xQueueCreate(10, sizeof(int));
  mutexSerial = xSemaphoreCreateMutex();

  xTaskCreatePinnedToCore(vTaskSensor,  "Sensor",  2048, NULL, 3, NULL,               0);
  xTaskCreatePinnedToCore(vTaskAtuador, "Atuador", 4096, NULL, 2, &taskAtuadorHandle, 1);

  attachInterrupt(digitalPinToInterrupt(PIN_BTN), isrBotao, FALLING);
}

void loop() {
  vTaskDelete(NULL);   // loop() não é usado; as tasks fazem o trabalho
}
