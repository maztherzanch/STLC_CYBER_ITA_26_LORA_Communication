/*
  ============================================================================
  CERCO VIRTUAL PARA GANADO - ESTACIÓN BASE (Nodo 3)
  Placa: Electronic Cats BastWAN conectada por USB a la laptop
  ============================================================================
  Puente bidireccional LoRa <-> Serial USB (115200 baudios).

  LoRa -> PC  :  RX,<paquete>,<RSSI>,<SNR>
                 ej.  RX,1,21.879012,-102.258034,23.4,0,9,152,-87,9.5
  PC -> LoRa  :  cualquier línea terminada en '\n' se transmite tal cual
                 ej.  SET_FENCE:21.8790,-102.2580,60,1
                 La base confirma con:  TX,<línea>
  Mensajes informativos de la base empiezan con '#'.

  *** Los parámetros de radio deben ser idénticos a los de los collares. ***
  ============================================================================
*/

#include <SPI.h>
#include <LoRa.h>

#define LORA_FRECUENCIA   915E6
#define LORA_SF           9
#define LORA_BW           125E3
#define LORA_CR           5
#define LORA_PREAMBULO    8
#define LORA_SYNC_WORD    0x12
#define LORA_TX_POTENCIA  17

#define RF_SWITCH_TX  LOW
#define RF_SWITCH_RX  HIGH

#define MAX_LINEA 100

char lineaPC[MAX_LINEA + 1];
int  largoLinea = 0;
bool lineaDesbordada = false;

void modoTx() {
#ifdef RFM_SWITCH
  digitalWrite(RFM_SWITCH, RF_SWITCH_TX);
#endif
}

void modoRx() {
#ifdef RFM_SWITCH
  digitalWrite(RFM_SWITCH, RF_SWITCH_RX);
#endif
}

bool iniciarRadio() {
#ifdef RFM_TCXO
  pinMode(RFM_TCXO, OUTPUT);
  digitalWrite(RFM_TCXO, HIGH);
#endif
#ifdef RFM_SWITCH
  pinMode(RFM_SWITCH, OUTPUT);
#endif
#if defined(RFM_RST) && defined(RFM_DIO0)
  LoRa.setPins(SS, RFM_RST, RFM_DIO0);
#endif

  if (!LoRa.begin(LORA_FRECUENCIA)) return false;

  LoRa.setSpreadingFactor(LORA_SF);
  LoRa.setSignalBandwidth(LORA_BW);
  LoRa.setCodingRate4(LORA_CR);
  LoRa.setPreambleLength(LORA_PREAMBULO);
  LoRa.setSyncWord(LORA_SYNC_WORD);
  LoRa.setTxPower(LORA_TX_POTENCIA, PA_OUTPUT_PA_BOOST_PIN);
  LoRa.enableCrc();
  modoRx();
  return true;
}

void transmitirComando(const char *cmd) {
  modoTx();
  LoRa.beginPacket();
  LoRa.print(cmd);
  LoRa.endPacket();
  modoRx();
  Serial.print(F("TX,"));
  Serial.println(cmd);
}

// Lee la línea que manda la PC sin bloquear el loop
void revisarSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;

    if (c == '\n') {
      if (!lineaDesbordada && largoLinea > 0) {
        lineaPC[largoLinea] = '\0';
        transmitirComando(lineaPC);
      } else if (lineaDesbordada) {
        Serial.println(F("#ERROR,comando demasiado largo"));
      }
      largoLinea = 0;
      lineaDesbordada = false;
    } else if (largoLinea < MAX_LINEA) {
      lineaPC[largoLinea++] = c;
    } else {
      lineaDesbordada = true;
    }
  }
}

void revisarRadio() {
  int tam = LoRa.parsePacket();
  if (tam == 0) return;

  char buf[128];
  int i = 0;
  bool imprimible = true;
  while (LoRa.available() && i < (int)sizeof(buf) - 1) {
    char c = (char)LoRa.read();
    if (c < 32 || c > 126) imprimible = false;
    buf[i++] = c;
  }
  buf[i] = '\0';
  while (LoRa.available()) LoRa.read();

  int   rssi = LoRa.packetRssi();
  float snr  = LoRa.packetSnr();

  digitalWrite(LED_BUILTIN, HIGH);

  if (imprimible && i > 0) {
    Serial.print(F("RX,"));
    Serial.print(buf);
    Serial.print(',');
    Serial.print(rssi);
    Serial.print(',');
    Serial.println(snr, 1);
  } else {
    // Paquete de otro dispositivo en 915 MHz o corrupto
    Serial.print(F("#DESCONOCIDO,"));
    Serial.print(rssi);
    Serial.print(',');
    Serial.println(snr, 1);
  }

  delay(20);
  digitalWrite(LED_BUILTIN, LOW);
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}   // espera breve al USB

  pinMode(LED_BUILTIN, OUTPUT);

  if (!iniciarRadio()) {
    Serial.println(F("#ERROR,radio LoRa no inicia"));
    while (true) {                              // parpadeo rápido = error
      digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
      delay(100);
    }
  }

  Serial.print(F("#BASE_LISTA,SF"));
  Serial.print(LORA_SF);
  Serial.print(F(",BW125,CR4/"));
  Serial.print(LORA_CR);
  Serial.print(F(","));
  Serial.print(LORA_TX_POTENCIA);
  Serial.println(F("dBm"));
}

void loop() {
  revisarSerial();
  revisarRadio();
}
