#include <SPI.h>
#include <LoRa.h>

// ---------- Pines ----------
#define PIN_ALARMA  5              // Buzzer activo o LED de alarma en el pin 5
#define PIN_LED     LED_BUILTIN    // LED integrado (pin 13), indica alarma
#define PIN_LED_ID1 6              // LED externo para Nodo ID 1
#define PIN_LED_ID2 9              // LED externo para Nodo ID 2

// ---------- Radio (DEBE ser igual en central y nodos) ----------
#define FRECUENCIA   915E6
#define SYNC_WORD    0x5A
#define ID_RED       0xA7

// ---------- Rango y tiempos ----------
#define RSSI_MINIMO          -90
#define HISTERESIS_DB        3
#define SUAVIZADO            0.5f
#define LECTURAS_DEBILES     3
#define TIEMPO_PERDIDO_MS    6000UL
#define DURACION_DESTELLO_MS 150
#define MAX_NODOS            10

// ---------- Tipos de paquete ----------
#define TIPO_JOIN  1
#define TIPO_BEAT  2
#define TIPO_ACK   3

struct Nodo {
  bool     activo;
  uint8_t  id;
  unsigned long ultimoLatido;
  float    rssi;
  uint8_t  debiles;
  bool     enAlarma;
};

Nodo nodos[MAX_NODOS];
unsigned long ultimoReporte = 0;
unsigned long tiempoLed1 = 0;
unsigned long tiempoLed2 = 0;

void radioRX() { digitalWrite(RFM_SWITCH, HIGH); }
void radioTX() { digitalWrite(RFM_SWITCH, LOW); }

int buscarNodo(uint8_t id) {
  for (int i = 0; i < MAX_NODOS; i++)
    if (nodos[i].activo && nodos[i].id == id) return i;
  return -1;
}

int registrarNodo(uint8_t id, int rssi) {
  for (int i = 0; i < MAX_NODOS; i++) {
    if (!nodos[i].activo) {
      nodos[i].activo = true;
      nodos[i].id = id;
      nodos[i].ultimoLatido = millis();
      nodos[i].rssi = rssi;
      nodos[i].debiles = 0;
      nodos[i].enAlarma = false;
      Serial.print("[+] Nodo "); Serial.print(id);
      Serial.print(" conectado (RSSI "); Serial.print(rssi); Serial.println(" dBm)");
      return i;
    }
  }
  Serial.println("[!] Tabla de nodos llena");
  return -1;
}

void enviarAck(uint8_t idNodo) {
  radioTX();
  LoRa.beginPacket();
  LoRa.write(ID_RED);
  LoRa.write(idNodo);
  LoRa.write(TIPO_ACK);
  LoRa.endPacket();
  radioRX();
}

void procesarPaquete(int tam) {
  if (tam < 3) { while (LoRa.available()) LoRa.read(); return; }

  uint8_t red  = LoRa.read();
  uint8_t id   = LoRa.read();
  uint8_t tipo = LoRa.read();
  while (LoRa.available()) LoRa.read();
  int rssi = LoRa.packetRssi();

  if (red != ID_RED) return;
  if (tipo != TIPO_JOIN && tipo != TIPO_BEAT) return;

  int i = buscarNodo(id);
  if (i < 0) i = registrarNodo(id, rssi);
  if (i < 0) return;
  if (tipo == TIPO_JOIN) enviarAck(id);

  // Enciende el LED correspondiente al ID que mando senal
  if (id == 1) {
    digitalWrite(PIN_LED_ID1, HIGH);
    tiempoLed1 = millis();
  } else if (id == 2) {
    digitalWrite(PIN_LED_ID2, HIGH);
    tiempoLed2 = millis();
  }

  Nodo &n = nodos[i];
  bool estabaPerdido = (millis() - n.ultimoLatido > TIEMPO_PERDIDO_MS);
  n.ultimoLatido = millis();

  if (estabaPerdido || rssi > n.rssi) n.rssi = rssi;
  else n.rssi = (1.0f - SUAVIZADO) * n.rssi + SUAVIZADO * rssi;

  if (n.rssi < RSSI_MINIMO) {
    if (n.debiles < 255) n.debiles++;
    if (n.debiles >= LECTURAS_DEBILES && !n.enAlarma) {
      n.enAlarma = true;
      Serial.print("[ALARMA] Nodo "); Serial.print(n.id);
      Serial.print(" salio del rango (RSSI "); Serial.print(n.rssi, 0); Serial.println(" dBm)");
    }
  } else if (n.rssi >= RSSI_MINIMO + HISTERESIS_DB) {
    n.debiles = 0;
    if (n.enAlarma) {
      n.enAlarma = false;
      Serial.print("[OK] Nodo "); Serial.print(n.id);
      Serial.print(" regreso al rango (RSSI "); Serial.print(n.rssi, 0); Serial.println(" dBm)");
    }
  }
}

void revisarTiempos() {
  unsigned long ahora = millis();
  for (int i = 0; i < MAX_NODOS; i++) {
    Nodo &n = nodos[i];
    if (n.activo && !n.enAlarma && ahora - n.ultimoLatido > TIEMPO_PERDIDO_MS) {
      n.enAlarma = true;
      Serial.print("[ALARMA] Nodo "); Serial.print(n.id); Serial.println(" sin senal (perdido)");
    }
  }
}

void actualizarAlarma() {
  bool hayAlarma = false;
  for (int i = 0; i < MAX_NODOS; i++)
    if (nodos[i].activo && nodos[i].enAlarma) hayAlarma = true;

  bool estado = hayAlarma && ((millis() / 300) % 2);
  digitalWrite(PIN_ALARMA, estado);
  digitalWrite(PIN_LED, estado);
}

void imprimirEstado() {
  Serial.println("---- Estado de nodos ----");
  bool alguno = false;
  for (int i = 0; i < MAX_NODOS; i++) {
    Nodo &n = nodos[i];
    if (!n.activo) continue;
    alguno = true;
    Serial.print("Nodo "); Serial.print(n.id);
    Serial.print(" | RSSI "); Serial.print(n.rssi, 0);
    Serial.print(" dBm | hace "); Serial.print((millis() - n.ultimoLatido) / 1000);
    Serial.println(n.enAlarma ? " s | FUERA DE RANGO" : " s | en rango");
  }
  if (!alguno) Serial.println("(sin nodos conectados)");
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_ALARMA, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_LED_ID1, OUTPUT);
  pinMode(PIN_LED_ID2, OUTPUT);
  digitalWrite(PIN_LED_ID1, LOW);
  digitalWrite(PIN_LED_ID2, LOW);

  pinMode(RFM_SWITCH, OUTPUT);
  radioRX();

  LoRa.setPins(SS, RFM_RST, RFM_DIO0);
  if (!LoRa.begin(FRECUENCIA)) {
    while (true) {
      Serial.println("Error al iniciar LoRa");
      digitalWrite(PIN_LED, !digitalRead(PIN_LED));
      delay(100);
    }
  }
  LoRa.setSyncWord(SYNC_WORD);
  LoRa.setSpreadingFactor(7);
  LoRa.setSignalBandwidth(125E3);
  LoRa.enableCrc();

  Serial.println("Central lista. Esperando nodos...");
}

void loop() {
  int tam = LoRa.parsePacket();
  if (tam) procesarPaquete(tam);

  if (millis() - tiempoLed1 >= DURACION_DESTELLO_MS) {
    digitalWrite(PIN_LED_ID1, LOW);
  }
  if (millis() - tiempoLed2 >= DURACION_DESTELLO_MS) {
    digitalWrite(PIN_LED_ID2, LOW);
  }

  revisarTiempos();
  actualizarAlarma();

  if (millis() - ultimoReporte > 5000) {
    ultimoReporte = millis();
    imprimirEstado();
  }
}