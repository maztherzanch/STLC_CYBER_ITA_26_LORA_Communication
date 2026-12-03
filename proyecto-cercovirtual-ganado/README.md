# 🐄 Proyecto: Cerco virtual para ganado con LoRa

Sistema que mantiene al ganado dentro de una **zona segura sin cercas físicas**.
Cada animal lleva un **collar** con GPS que calcula su distancia al centro del cerco; si se acerca al límite
avisa con sonido y, si lo cruza, activa un estímulo (vibración / LED). Una **estación base** recibe todo por LoRa
y lo muestra en un **dashboard web** con mapa, desde donde también se configura el cerco.

```
 ┌──────────┐   LoRa 915 MHz   ┌──────────┐   USB (Serial)   ┌───────────────┐
 │ Collar 1 │ ───────────────► │          │ ───────────────► │   Dashboard   │
 └──────────┘ ◄─────────────── │   Base   │ ◄─────────────── │  (Flask, web) │
 ┌──────────┐   telemetría /   │          │  comandos del    │ 127.0.0.1:5000│
 │ Collar 2 │   comandos       └──────────┘  cerco           └───────────────┘
 └──────────┘
```

---

## 📁 Estructura

```
proyecto-cercovirtual-ganado/
├── base/
│   └── base.ino            # Puente LoRa <-> USB (va conectada a la laptop)
├── collar/
│   └── collar.ino          # GPS + lógica del cerco + alarma (uno por animal)
├── dashboard/
│   ├── app.py              # Servidor web (mapa, estado, envío del cerco)
│   ├── requirements.txt    # Dependencias de Python
│   └── templates/index.html
├── docs/
│   ├── Proyecto_cerco_virtual_ganado.pdf   # Reporte completo
│   └── guia_rapida.md                      # Guía original resumida
└── README.md
```

---

## 🧰 Lo que necesitas

### Hardware
| Cantidad | Componente | Uso |
|---|---|---|
| 3 | BastWAN (Electronic Cats, RAK4260) **con antena** | 2 collares + 1 base |
| 2 | GPS u-blox NEO-6M | Uno por collar |
| 2 | Piezo **pasivo** | Aviso sonoro |
| 2 | LED + resistencia 330 Ω | Simula el estímulo |
| 2 | Batería LiPo 3.7 V (opcional) | Alimentación del collar |
| — | Motor vibrador + 2N2222 + 1 kΩ + diodo 1N4148 (opcional) | Estímulo real |

### Software
- **Arduino IDE** con la placa **"Electronic Cats SAMD Boards" → BastWAN**
- Librerías (Gestor de librerías): **LoRa** (Sandeep Mistry) y **TinyGPSPlus** (Mikal Hart)
- **Python 3.9+** para el dashboard

> ⚠️ **Nunca transmitas sin la antena conectada**: puedes dañar el radio.

---

## 🔌 Conexiones del collar (lógica de 3.3 V)

| Componente | Pin del componente | Pin de la BastWAN |
|---|---|---|
| GPS NEO-6M | VCC / GND | 3V / GND |
| | TX → | RX (Serial1) |
| | RX ← | TX (Serial1) |
| Piezo pasivo | + / − | **D12** / GND |
| LED (estímulo) | ánodo (con 330 Ω) / cátodo | **D11** / GND |
| Batería LiPo | — | Conector JST |

**Motor vibrador** (un pin no da suficiente corriente, usa transistor):
```
D11 ──[1 kΩ]── Base (2N2222)      Emisor ── GND
Colector ── Motor (−)             Motor (+) ── 3V o VBAT
Diodo 1N4148 en paralelo con el motor (cátodo hacia +)
```
Puedes usar otros pines cambiando `PIN_BUZZER` y `PIN_VIBRADOR` en `collar.ino`.

La **base** no lleva nada extra: solo la antena y el cable USB a la laptop.

---

## 🚀 Puesta en marcha (paso a paso)

### 1. Cargar los collares
1. Abre `collar/collar.ino`.
2. Deja `#define ID_COLLAR 1` y súbelo a la **primera** placa.
3. Cambia a `#define ID_COLLAR 2` y súbelo a la **segunda** placa.
4. Al encender, el collar pita **1 vez** (ID 1) o **2 veces** (ID 2).

### 2. Cargar la base
1. Sube `base/base.ino` a la **tercera** placa.
2. Abre el Monitor Serie a **115200** baudios: debe aparecer `#BASE_LISTA,SF9,...`.
3. **Cierra el Monitor Serie** antes de usar el dashboard (el puerto solo lo puede usar un programa).

### 3. Iniciar el dashboard
```bash
cd dashboard
pip install -r requirements.txt

python app.py --sim              # Prueba sin hardware (collares simulados)
python app.py --listar           # Ver los puertos disponibles
python app.py --puerto COM5      # Con la base conectada (Linux: /dev/ttyACM0)
```
Abre **http://127.0.0.1:5000** en el navegador.

### 4. Configurar el cerco
1. Haz clic en el mapa para elegir el **centro**.
2. Escribe el **radio** en metros (10 – 5000 m).
3. Pulsa **"Enviar cerco"**. Cada collar confirma con `ACK`; si no responde, se reintenta hasta 4 veces.

Opciones extra de `app.py`: `--baud 115200` (velocidad serie) y `--web 5000` (puerto web).

---

## ⚙️ ¿Cómo funciona?

### Zonas del collar
| Estado | Significado | Qué hace el collar | Reporta cada |
|---|---|---|---|
| `0` Segura | Dentro del cerco | Nada | 10 – 15 s |
| `1` Advertencia | A menos de **8 m** del límite | Pitidos | 3 – 5 s |
| `2` Infracción | Fuera del cerco | Estímulo 10 s, pausa 20 s (máx. 3 ciclos) | 2 – 3 s |
| `3` Sin GPS | Posición no confiable | **Ningún estímulo** | 12 – 16 s |

- Un cambio de zona se confirma con **2 lecturas seguidas** y **2 m de histéresis**, para que los saltos del GPS no disparen alarmas.
- El GPS se considera no confiable con menos de 4 satélites, HDOP > 5 o datos de más de 3 s.

### Mensajes (protocolo)
| Dirección | Formato | Ejemplo |
|---|---|---|
| Collar → Base | `ID,LAT,LON,DISTANCIA,ESTADO,SATELITES,SEQ` | `1,21.879012,-102.258034,23.4,0,9,152` |
| Base → PC | `RX,<paquete>,<RSSI>,<SNR>` | `RX,1,21.87...,152,-87,9.5` |
| PC → Collares | `SET_FENCE:LAT,LON,RADIO[,ID]` (ID 0 = todos) | `SET_FENCE:21.8790,-102.2580,60,1` |
| PC → Collar | `PING` o `PING:ID` | `PING:2` |
| Collar → Base | `ACK,ID,LAT,LON,RADIO` | `ACK,1,21.8790,-102.2580,60` |

### Perfil de radio (igual en las 3 placas)
| Parámetro | Valor | Motivo |
|---|---|---|
| Frecuencia | 915 MHz | Banda ISM en México |
| Spreading Factor | 9 | ~40 % más alcance que SF7 con obstáculos |
| Ancho de banda | 125 kHz | Estándar, buena sensibilidad |
| Coding rate | 4/5 | Mínima sobrecarga |
| Potencia | 17 dBm | Buen alcance sin gastar tanta batería |
| Sync Word | 0x12 | Red privada |
| Tiempo en el aire | ≈290 ms / paquete | Suficiente para 2 collares |

> Si pierdes más del 10 % de paquetes, sube `LORA_SF` a 10 en **los tres** programas. Si el enlace sobra, baja a SF7 para ahorrar batería.

---

## 📶 Prueba de alcance
1. Coloca la base en un punto alto.
2. Camina con un collar y quédate **2 minutos** en cada punto (≈100 m, ≈400 m, ≈1 km).
3. El dashboard muestra en vivo el **RSSI** y el **% de paquetes perdidos**.
4. Todo se guarda en `dashboard/registros/telemetria_AAAAMMDD.csv` (RSSI, SNR y secuencia).
5. Criterio: enlace bueno si RSSI > **−120 dBm** y pérdida < **10 %**.

---

## 🛠️ Problemas comunes
| Síntoma | Solución |
|---|---|
| El dashboard no abre el puerto | Cierra el Monitor Serie de Arduino; revisa el puerto con `--listar` |
| La base no muestra `#BASE_LISTA` | Revisa la placa seleccionada (BastWAN) y vuelve a subir el código |
| Los collares envían pero no reciben (o al revés) | Intercambia `RF_SWITCH_TX` y `RF_SWITCH_RX` en los tres programas |
| Collar siempre en estado 3 | Sal al exterior; el GPS tarda 1–5 min en fijar la primera vez |
| No llega nada a la base | Verifica antenas y que SF, BW y Sync Word sean iguales en las 3 placas |

---

## 📄 Documentación
El reporte completo está en [`docs/Proyecto_cerco_virtual_ganado.pdf`](docs/Proyecto_cerco_virtual_ganado.pdf).
