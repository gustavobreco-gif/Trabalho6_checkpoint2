# Prática 6 – Multitarefa e multinúcleo com FreeRTOS na ESP32

**SEL0337 – Projetos em Sistemas Embarcados · USP · Checkpoint 2**

| Integrante | Nº USP |
|---|---|
| Gustavo Breda Coelho | 14746742 |
| antonio rosa galindo | 15440868 |

## 1. Aplicação

Controle de intensidade com alarme de nível. Um potenciômetro faz o papel de sensor analógico. O brilho de um LED acompanha a leitura por PWM e um buzzer é acionado quando o valor passa de 3700 (cerca de 90% do fundo de escala). Um botão habilita ou desabilita o buzzer, e o estado é exibido no monitor serial.

## 2. Esquemático

![Esquemático no Wokwi](imagens/esquematico_wokwi.JPEEG)

| Componente | Ligação na ESP32 | Função |
|---|---|---|
| Potenciômetro | extremos em 3V3 e GND, cursor no GPIO 34 | Entrada analógica (ADC1) |
| LED com resistor em série | GPIO 18 → resistor → LED → GND | Saída PWM |
| Buzzer ativo | GPIO 19 e GND | Alarme sonoro |
| Botão | GPIO 4 e GND | Habilita/desabilita o buzzer (pull-up interno) |

## 3. Conceitos envolvidos

### 3.1 RTOS e FreeRTOS
Em um sistema de tempo real, a resposta precisa estar correta e chegar dentro do prazo (*deadline*). O FreeRTOS usa escalonamento preemptivo por prioridades: em cada núcleo, executa a task pronta de maior prioridade. Uma task bloqueada (esperando tempo ou dados) libera a CPU.

### 3.2 Tasks, prazos e prioridades

| Task | Ativação | Prazo e consequência do atraso | Prioridade | Core |
|---|---|---|---|---|
| `vTaskSensor` | Periódica, 20 ms | Antes do próximo período; atraso torna a amostragem irregular | 3 (maior) | 0 |
| `vTaskAtuador` | Chegada de dado na fila | Flexível (*soft*); atraso retarda LED e alarme | 2 | 1 |

`vTaskDelayUntil()` mantém o período de amostragem fixo, sem acumular o tempo de execução. Como as tasks estão em núcleos diferentes, uma não preempta a outra: a prioridade vale na disputa com as demais tasks de cada núcleo.

### 3.3 Processamento multinúcleo
A ESP32 DevKit possui dois núcleos Xtensa LX6. `xTaskCreatePinnedToCore()` fixa a leitura no core 0 e o acionamento no core 1, permitindo paralelismo.

### 3.4 Comunicação e sincronização
- **Fila (`filaPot`)**: leva as leituras de uma task à outra, com até 10 valores, sem variável global compartilhada para o dado. Se estiver cheia, a nova leitura é descartada para não bloquear a amostragem.
- **Notificação de task**: a interrupção do botão apenas avisa a task do atuador, que faz o tratamento fora da ISR. Há *debounce* de 200 ms.
- **Mutex (`mutexSerial`)**: protege a porta serial. Na versão atual somente `vTaskAtuador` imprime, então não há disputa; o mutex deixa o acesso preparado para outras tasks.

### 3.5 Deadlock e inversão de prioridade
Há um único mutex, sem aquisição aninhada, o que evita *deadlock* entre recursos. A inversão de prioridade ocorre quando uma task de alta prioridade espera um recurso retido por uma de menor prioridade. O mutex do FreeRTOS reduz esse efeito com herança de prioridade. A task de amostragem não usa o mutex.

### 3.6 Tasks no RTOS × processos e threads no Linux

| Aspecto | Linux | FreeRTOS na ESP32 |
|---|---|---|
| Memória | Processos isolados; threads compartilham a memória do processo | Tasks compartilham o mesmo espaço de endereçamento |
| Criação | `fork()`, `pthread_create()` | `xTaskCreate()`, `xTaskCreatePinnedToCore()` |
| Escalonamento | Padrão busca dividir a CPU de forma justa; há políticas de tempo real | Preemptivo por prioridade |
| Previsibilidade | Kernel padrão não garante prazos | Latência baixa e previsível, se bem projetado |
| Comunicação | Pipes, sockets, memória compartilhada, mutex | Filas, notificações, semáforos, mutex |

Uma task se assemelha a uma thread, pois compartilha memória e exige sincronização.

## 4. Programa

Código completo: [`pratica6_freertos.ino`](pratica6_freertos/pratica6_freertos.ino) (Arduino-ESP32 3.x, serial em 115200).

**Criação das tasks** (função, nome, pilha em bytes, parâmetro, prioridade, handle, núcleo):

```cpp
xTaskCreatePinnedToCore(vTaskSensor,  "Sensor",  2048, NULL, 3, NULL,               0);
xTaskCreatePinnedToCore(vTaskAtuador, "Atuador", 4096, NULL, 2, &taskAtuadorHandle, 1);
```

**Amostragem periódica**:

```cpp
int leitura = analogRead(PIN_POT);
xQueueSend(filaPot, &leitura, 0);
vTaskDelayUntil(&ultimaAcordada, pdMS_TO_TICKS(20));
```

**Acionamento**: converte 12 bits (ADC) em 10 bits (PWM) e decide o alarme.

```cpp
int duty = map(leitura, 0, 4095, 0, 1023);
ledcWrite(PIN_LED, duty);
bool alarme = (leitura > 3700) && buzzerHabilitado;
digitalWrite(PIN_BUZZER, alarme);
```

**Interrupção do botão**:

```cpp
vTaskNotifyGiveFromISR(taskAtuadorHandle, &acordar);
if (acordar) portYIELD_FROM_ISR();
```

```mermaid
flowchart LR
  P[Potenciômetro] --> S[vTaskSensor<br>core 0]
  S -->|filaPot| A[vTaskAtuador<br>core 1]
  B[Botão] -->|ISR + notificação| A
  A --> L[LED PWM]
  A --> Z[Buzzer]
  A -->|mutexSerial| M[Monitor serial]
```

## 5. Montagem e resultados

![Circuito em funcionamento](imagens/circuito_funcionando.jpg)

![Monitor serial](imagens/terminal.png)

Vídeo (opcional): PREENCHER

| Teste | Esperado | Observado |
|---|---|---|
| Girar o potenciômetro | Brilho do LED varia | PREENCHER |
| Leitura acima de 3700 | Buzzer liga | PREENCHER |
| Pressionar o botão | Buzzer alterna entre habilitado e desabilitado | PREENCHER |

## 6. Conclusão

A aplicação foi dividida em aquisição e acionamento, executados em núcleos diferentes e ligados por uma fila, com o botão tratado por interrupção e notificação. PREENCHER: o que funcionou nos testes, dificuldades encontradas e melhorias.

## Referências
- Roteiro da Prática 6 – SEL0337
- Documentação do FreeRTOS
- Documentação da Espressif (Arduino-ESP32)
