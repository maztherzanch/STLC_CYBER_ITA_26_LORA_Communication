/*
  ============================================================================
  CERCO VIRTUAL PARA GANADO - COLLAR (Nodo 1 y Nodo 2)
  Placa: Electronic Cats BastWAN (SAMR34 / RAK4260, radio LoRa SX1276 interno)
  GPS:   u-blox NEO-6M en Serial1 a 9600 baudios
  ============================================================================

  Librerías (Gestor de librerías del Arduino IDE):
    - LoRa         de Sandeep Mistry
    - TinyGPSPlus  de Mikal Hart

  Perfil de radio "equilibrado":
    SF9 + BW 125 kHz + CR 4/5 + 17 dBm
    - Unos 5 dB más de sensibilidad que SF7 (≈ -129 dBm), lo que da
      alrededor de 40 % más distancia en entornos con edificios y árboles.
    - Un paquete de ~40 bytes tarda ≈ 290 ms en el aire: suficiente para
      reportar cada 3 s con dos collares sin saturar el canal.
    *** Estos parámetros DEBEN ser idénticos en la estación base. ***

  Paquete de telemetría (texto):
    ID,LAT,LON,DISTANCIA,ESTADO,SATELITES,SEQ
    ESTADO: 0 = segura, 1 = advertencia, 2 = infracción, 3 = sin GPS
    SEQ:    contador de paquetes (sirve para medir la pérdida y el alcance)

  Comandos que acepta desde la base:
    SET_FENCE:LAT,LON,RADIO          -> aplica a todos los collares
    SET_FENCE:LAT,LON,RADIO,ID       -> solo al collar con ese ID (0 = todos)
    PING  o  PING:ID                 -> el collar responde con telemetría
  Respuesta a SET_FENCE:
    ACK,ID,LAT,LON,RADIO
  ============================================================================
*/

#include <SPI.h>
#include <LoRa.h>
#include <TinyGPSPlus.h>

// ============================ 1. IDENTIDAD ===================================
#define ID_COLLAR 1            // <-- Cambia a 2 para el segundo collar

// ============================ 2. RADIO =======================================
#define LORA_FRECUENCIA   915E6
#define LORA_SF           9        // 7 = rápido/corto ... 12 = lento/largo
#define LORA_BW           125E3
#define LORA_CR           5        // 4/5
#define LORA_PREAMBULO    8
#define LORA_SYNC_WORD    0x12     // red privada (igual en la base)
#define LORA_TX_POTENCIA  17       // dBm (2..20 con PA_BOOST)

// Polaridad del conmutador de antena de la BastWAN (pin RFM_SWITCH).
// Si el collar transmite pero no recibe comandos (o al revés), intercambia
// estos dos valores. Compáralos con el ejemplo LoRa de la BastWAN en
// Archivo > Ejemplos del core de Electronic Cats.
#define RF_SWITCH_TX  LOW
#define RF_SWITCH_RX  HIGH

// ============================ 3. PINES =======================================
#define PIN_BUZZER     12          // Piezo PASIVO (se usa tone())
#define PIN_VIBRADOR   11          // LED y/o transistor del motor vibrador
#define BUZZER_FREQ    2700        // Hz, frecuencia de resonancia típica de un piezo

// ============================ 4. GEOCERCA ====================================
// Valores iniciales (aproximados, ITA). Se pueden cambiar desde el dashboard.
double cercoLat   = 21.8790;
double cercoLon   = -102.2580;
double cercoRadio = 50.0;          // metros

#define BANDA_ADVERTENCIA  8.0     // metros antes del límite (franja de 5-10 m)
#define HISTERESIS         2.0     // metros, evita que el estado "parpadee"
#define RADIO_MIN          10.0
#define RADIO_MAX          5000.0

// ============================ 5. CALIDAD GPS =================================
#define GPS_BAUD               9600
#define GPS_MAX_EDAD_MS        3000   // posición más vieja que esto = no válida
#define GPS_MIN_SATS           4
#define GPS_MAX_HDOP           5.0
#define LECTURAS_CONFIRMACION  2      // lecturas seguidas para cambiar de zona

// ============================ 6. TIEMPOS =====================================
// Intervalos de telemetría (min..max) en ms; el valor aleatorio es el jitter.
#define TX_SEGURA_MIN   10000
#define TX_SEGURA_MAX   15000
#define TX_ADV_MIN       3000
#define TX_ADV_MAX       5000
#define TX_INFRA_MIN     2000
#define TX_INFRA_MAX     3000
#define TX_SINGPS_MIN   12000
#define TX_SINGPS_MAX   16000

// Límites de bienestar animal para el estímulo en infracción:
// 10 s encendido, 20 s de pausa, máximo 3 ciclos por episodio.
// El episodio solo se reinicia cuando el animal vuelve a la zona segura.
#define INFRA_ON_MS       10000
#define INFRA_PAUSA_MS    20000
#define INFRA_MAX_CICLOS  3

#define REINTENTO_RADIO_MS 30000

// ============================================================================

enum Estado : uint8_t { SEGURA = 0, ADVERTENCIA = 1, INFRACCION = 2, SIN_GPS = 3 };

TinyGPSPlus gps;

Estado  estado          = SIN_GPS;
Estado  candidato       = SIN_GPS;
uint8_t conteoCandidato = 0;

double   ultimaLat  = 0.0;
double   ultimaLon  = 0.0;
double   ultimaDist = -1.0;
uint8_t  ultimosSats = 0;
uint32_t seq = 0;

bool          radioOk          = false;
unsigned long proximoTx        = 0;
unsigned long ultimoReintento  = 0;
unsigned long ultimaRevisionGps = 0;

bool          ackPendiente = false;
unsigned long momentoAck   = 0;

bool          episodioActivo   = false;
unsigned long inicioInfraccion = 0;

bool avisoCableadoGps = false;

// ----------------------------------------------------------------------------
// Radio
// ----------------------------------------------------------------------------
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
  digitalWrite(RFM_TCXO, HIGH);      // alimenta el oscilador del radio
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

void transmitir(const String &mensaje) {
  if (!radioOk) return;
  modoTx();
  LoRa.beginPacket();
  LoRa.print(mensaje);
  LoRa.endPacket();                  // bloquea ≈ 290 ms con SF9
  modoRx();
  Serial.print(F("[TX] "));
  Serial.println(mensaje);
}

// ----------------------------------------------------------------------------
// GPS
// ----------------------------------------------------------------------------
// Envía un comando PUBX con su checksum calculado.
void enviarPUBX(const char *cuerpo) {
  uint8_t cs = 0;
  for (const char *c = cuerpo; *c; c++) cs ^= (uint8_t)*c;
  Serial1.print('$');
  Serial1.print(cuerpo);
  Serial1.print('*');
  if (cs < 0x10) Serial1.print('0');
  Serial1.print(cs, HEX);
  Serial1.print("\r\n");
}

// Deja solo GGA y RMC (lo que usa TinyGPSPlus). Menos tráfico serie = menos
// caracteres perdidos mientras el radio transmite. Si el GPS no lo acepta,
// el collar sigue funcionando igual.
void configurarGPS() {
  enviarPUBX("PUBX,40,GSV,0,0,0,0,0,0");
  enviarPUBX("PUBX,40,GSA,0,0,0,0,0,0");
  enviarPUBX("PUBX,40,GLL,0,0,0,0,0,0");
  enviarPUBX("PUBX,40,VTG,0,0,0,0,0,0");
}

bool gpsValido() {
  if (!gps.location.isValid()) return false;
  if (gps.location.age() > GPS_MAX_EDAD_MS) return false;
  if (gps.satellites.isValid() && gps.satellites.value() < GPS_MIN_SATS) return false;
  if (gps.hdop.isValid() && gps.hdop.hdop() > GPS_MAX_HDOP) return false;
  return true;
}

// ----------------------------------------------------------------------------
// Geocerca
// ----------------------------------------------------------------------------
double bandaEfectiva() {
  // En cercos muy pequeños la banda no puede ocupar más de la mitad del radio
  return min(BANDA_ADVERTENCIA, cercoRadio / 2.0);
}

Estado zonaPorDistancia(double d) {
  double limiteAdv = cercoRadio - bandaEfectiva();

  // Histéresis: para "salir" de una zona hay que alejarse HISTERESIS metros
  double umbralInfra = (estado == INFRACCION) ? cercoRadio - HISTERESIS : cercoRadio;
  double umbralAdv   = (estado == ADVERTENCIA || estado == INFRACCION)
                         ? limiteAdv - HISTERESIS : limiteAdv;

  if (d > umbralInfra) return INFRACCION;
  if (d > umbralAdv)   return ADVERTENCIA;
  return SEGURA;
}

unsigned long intervaloAleatorio(Estado e) {
  switch (e) {
    case SEGURA:      return random(TX_SEGURA_MIN, TX_SEGURA_MAX + 1);
    case ADVERTENCIA: return random(TX_ADV_MIN,    TX_ADV_MAX + 1);
    case INFRACCION:  return random(TX_INFRA_MIN,  TX_INFRA_MAX + 1);
    default:          return random(TX_SINGPS_MIN, TX_SINGPS_MAX + 1);
  }
}

void cambiarEstado(Estado nuevo) {
  Serial.print(F("[ZONA] "));
  Serial.print(estado);
  Serial.print(F(" -> "));
  Serial.println(nuevo);

  estado = nuevo;
  conteoCandidato = 0;

  if (nuevo == INFRACCION && !episodioActivo) {
    episodioActivo = true;
    inicioInfraccion = millis();
  }
  if (nuevo == SEGURA) episodioActivo = false;

  // Alerta prioritaria inmediata en infracción; los demás cambios se
  // reportan pronto con un pequeño jitter.
  proximoTx = millis() + (nuevo == INFRACCION ? 0 : random(50, 400));
}

void evaluarPosicion() {
  Estado nuevo;

  if (gpsValido()) {
    ultimaLat  = gps.location.lat();
    ultimaLon  = gps.location.lng();
    ultimaDist = TinyGPSPlus::distanceBetween(ultimaLat, ultimaLon, cercoLat, cercoLon);
    nuevo = zonaPorDistancia(ultimaDist);
  } else {
    nuevo = SIN_GPS;   // sin posición confiable: nunca se estimula al animal
  }
  ultimosSats = gps.satellites.isValid() ? gps.satellites.value() : 0;

  if (nuevo == estado) {
    candidato = estado;
    conteoCandidato = 0;
    return;
  }

  // Se exige confirmar el cambio en lecturas consecutivas (filtra saltos del GPS)
  if (nuevo == candidato) {
    conteoCandidato++;
  } else {
    candidato = nuevo;
    conteoCandidato = 1;
  }
  if (conteoCandidato >= LECTURAS_CONFIRMACION) cambiarEstado(nuevo);
}

// ----------------------------------------------------------------------------
// Buzzer y vibrador (no bloqueante)
// ----------------------------------------------------------------------------
void actualizarEstimulo(unsigned long ahora) {
  static bool buzzerOn = false;
  static bool vibOn = false;
  bool quiereBuzzer = false;
  bool quiereVib = false;

  if (estado == ADVERTENCIA) {
    quiereBuzzer = (ahora % 1000UL) < 150UL;             // pitido corto cada 1 s
  } else if (estado == INFRACCION && episodioActivo) {
    unsigned long t = ahora - inicioInfraccion;
    unsigned long ciclo = (unsigned long)INFRA_ON_MS + INFRA_PAUSA_MS;
    if (t < ciclo * INFRA_MAX_CICLOS && (t % ciclo) < INFRA_ON_MS) {
      quiereBuzzer = true;                                // tono continuo
      quiereVib = (t % 1000UL) < 500UL;                   // vibración 0.5 s / 0.5 s
    }
  }

  if (quiereBuzzer != buzzerOn) {
    if (quiereBuzzer) tone(PIN_BUZZER, BUZZER_FREQ);
    else              noTone(PIN_BUZZER);
    buzzerOn = quiereBuzzer;
  }
  if (quiereVib != vibOn) {
    digitalWrite(PIN_VIBRADOR, quiereVib ? HIGH : LOW);
    vibOn = quiereVib;
  }
}

// ----------------------------------------------------------------------------
// Telemetría y comandos
// ----------------------------------------------------------------------------
void enviarTelemetria() {
  String p;
  p.reserve(64);
  p += String(ID_COLLAR);        p += ',';
  p += String(ultimaLat, 6);     p += ',';
  p += String(ultimaLon, 6);     p += ',';
  p += String(ultimaDist, 1);    p += ',';
  p += String((int)estado);      p += ',';
  p += String(ultimosSats);      p += ',';
  p += String(seq++);
  transmitir(p);
}

void enviarAck() {
  String p = "ACK,";
  p += String(ID_COLLAR);        p += ',';
  p += String(cercoLat, 6);      p += ',';
  p += String(cercoLon, 6);      p += ',';
  p += String(cercoRadio, 1);
  transmitir(p);
}

void procesarComando(char *cmd) {
  if (strncmp(cmd, "SET_FENCE:", 10) == 0) {
    double v[4];
    int n = 0;
    char *p = cmd + 10;
    while (n < 4 && *p) {
      char *fin;
      v[n] = strtod(p, &fin);
      if (fin == p) break;
      n++;
      p = fin;
      if (*p == ',') p++;
      else break;
    }
    if (n < 3) return;

    int destino = (n == 4) ? (int)v[3] : 0;
    if (destino != 0 && destino != ID_COLLAR) return;

    double lat = v[0], lon = v[1], radio = v[2];
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180) return;
    if (radio < RADIO_MIN || radio > RADIO_MAX) return;

    cercoLat = lat;
    cercoLon = lon;
    cercoRadio = radio;
    conteoCandidato = 0;
    Serial.println(F("[CMD] Nuevo cerco aplicado"));

    // Respuesta con retardo aleatorio para que los dos collares no choquen
    ackPendiente = true;
    momentoAck = millis() + random(300, 1500);
  }
  else if (strncmp(cmd, "PING", 4) == 0) {
    int destino = (cmd[4] == ':') ? atoi(cmd + 5) : 0;
    if (destino == 0 || destino == ID_COLLAR) {
      proximoTx = millis() + random(100, 1200);
    }
  }
  // Cualquier otro paquete (p. ej. la telemetría del otro collar) se ignora.
}

void revisarRadio() {
  if (!radioOk) return;
  int tam = LoRa.parsePacket();
  if (tam == 0) return;

  char buf[96];
  int i = 0;
  while (LoRa.available() && i < (int)sizeof(buf) - 1) buf[i++] = (char)LoRa.read();
  buf[i] = '\0';
  while (LoRa.available()) LoRa.read();

  if (isalpha((unsigned char)buf[0])) {
    Serial.print(F("[RX] "));
    Serial.print(buf);
    Serial.print(F("  RSSI="));
    Serial.println(LoRa.packetRssi());
    procesarComando(buf);
  }
}

// ----------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);              // solo depuración; NO se espera al USB
  Serial1.begin(GPS_BAUD);

  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_VIBRADOR, OUTPUT);
  digitalWrite(PIN_VIBRADOR, LOW);

  randomSeed(analogRead(A0) ^ (micros() << 4) ^ (ID_COLLAR * 7919UL));

  delay(500);
  configurarGPS();

  radioOk = iniciarRadio();
  Serial.println(radioOk ? F("[OK] Radio LoRa listo") : F("[ERROR] Radio LoRa no inicia"));

  // Pitido de arranque: 1 pitido = collar 1, 2 pitidos = collar 2
  for (int k = 0; k < ID_COLLAR; k++) {
    tone(PIN_BUZZER, BUZZER_FREQ, 120);
    delay(250);
  }

  proximoTx = millis() + random(1000, 4000);
}

void loop() {
  unsigned long ahora = millis();

  // 1) GPS: evaluar cada posición nueva
  while (Serial1.available()) {
    if (gps.encode(Serial1.read()) && gps.location.isUpdated()) {
      evaluarPosicion();
    }
  }

  // 2) Cada segundo, detectar pérdida de señal GPS aunque no lleguen datos
  if (ahora - ultimaRevisionGps >= 1000) {
    ultimaRevisionGps = ahora;
    if (!gpsValido()) evaluarPosicion();

    if (!avisoCableadoGps && ahora > 5000 && gps.charsProcessed() < 10) {
      Serial.println(F("[ERROR] No llegan datos del GPS: revisa TX/RX y alimentación"));
      avisoCableadoGps = true;
    }
  }

  // 3) Estímulo (funciona aunque el radio falle: la lógica es local)
  actualizarEstimulo(ahora);

  // 4) Comandos desde la base
  revisarRadio();

  // 5) ACK pendiente
  if (ackPendiente && (long)(ahora - momentoAck) >= 0) {
    ackPendiente = false;
    enviarAck();
  }

  // 6) Telemetría periódica
  if ((long)(ahora - proximoTx) >= 0) {
    enviarTelemetria();
    proximoTx = millis() + intervaloAleatorio(estado);
  }

  // 7) Si el radio falló al inicio, reintentar sin detener el collar
  if (!radioOk && ahora - ultimoReintento > REINTENTO_RADIO_MS) {
    ultimoReintento = ahora;
    radioOk = iniciarRadio();
  }
}
