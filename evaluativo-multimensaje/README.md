# 📝 Evaluativo: Multimensaje LoRa

Práctica evaluativa que amplía la recepción múltiple. Una **central** recibe mensajes de varios
**nodos** LoRa y **enciende un LED distinto según el nodo que transmite**, así se ve a simple vista
quién está enviando. También vigila la señal de cada nodo y activa una alarma si alguno sale de rango
o deja de transmitir.

```
 ┌────────┐  JOIN / BEAT              ┌─────────┐ ──► 💡 LED pin 6  (destello: Nodo 1)
 │ Nodo 1 │ ────────────────────────► │         │ ──► 💡 LED pin 9  (destello: Nodo 2)
 └────────┘ ◄──────── ACK ─────────── │ Central │ ──► 🔔 Alarma pin 5 (fuera de rango)
 ┌────────┐  JOIN / BEAT              │         │ ──► 🖥️ Monitor Serie (estado cada 5 s)
 │ Nodo 2 │ ────────────────────────► └─────────┘
 └────────┘ ◄──────── ACK ──────────
```

---

## 📁 Estructura

```
evaluativo-multimensaje/
├── central/
│   └── central.ino     # Recibe mensajes, LED por nodo, RSSI y alarma
├── nodo/
│   └── nodo.ino        # Se une a la central y manda latidos
├── docs/
│   └── Evaluativo_multimensaje_LoRa.pdf
└── README.md
```

---

## 🧰 Lo que necesitas

### Hardware
| Cantidad | Componente | Uso |
|---|---|---|
| 1 | BastWAN (Electronic Cats, RAK4260) con antena | Central |
| 2 | BastWAN con antena | Nodo 1 y Nodo 2 |
| 2 | LED + resistencia 330 Ω | Indicador de cada nodo |
| 1 | Buzzer activo o LED | Alarma |

> ⚠️ Nunca transmitas sin la antena conectada.

### Software
- **Arduino IDE** con la placa **"Electronic Cats SAMD Boards" → BastWAN**
- Librería **LoRa** de Sandeep Mistry

---

## 🔌 Conexiones de la central

| Componente | Pin de la BastWAN |
|---|---|
| LED del **Nodo 1** (ánodo, con 330 Ω) | **6** |
| LED del **Nodo 2** (ánodo, con 330 Ω) | **9** |
| Buzzer / LED de alarma (+) | **5** |
| Cátodos y (−) del buzzer | GND |

Los nodos no necesitan nada extra: usan su LED integrado.

---

## 🚀 Cómo usarlo

1. **Central:** conecta los LEDs y el buzzer, y sube `central/central.ino`.
2. **Nodo 1:** en `nodo/nodo.ino` deja `#define ID_NODO 1` y súbelo.
3. **Nodo 2:** cambia a `#define ID_NODO 2` y súbelo a otra placa. **El ID no se puede repetir.**
4. Abre el **Monitor Serie a 115200 baudios** en la central.
5. Verifica:
   - El LED del pin 6 destella cada vez que llega un mensaje del Nodo 1, y el del pin 9 con el Nodo 2.
   - Al alejar o apagar un nodo, suena la alarma y aparece `[ALARMA]` en el monitor.

**LED integrado del nodo:** parpadea mientras busca a la central y queda **fijo** al conectarse.

---

## ⚙️ ¿Cómo funciona?

1. El nodo manda `JOIN` cada ~3 s hasta recibir `ACK` de la central.
2. Ya conectado, manda un latido (`BEAT`) cada ~1 s, con un pequeño retraso aleatorio para no chocar con otros nodos.
3. Con cada mensaje, la central hace **destellar 150 ms** el LED del nodo (ID 1 → pin 6, ID 2 → pin 9).
4. Un nodo queda **fuera de rango** si su RSSI está por debajo de **−90 dBm** en 3 lecturas seguidas, o si pasan **6 s** sin mensajes.
5. Cada **5 s** la central imprime una tabla con el ID, RSSI, tiempo desde el último mensaje y estado de cada nodo.

### Ejemplo del Monitor Serie
```
Central lista. Esperando nodos...
[+] Nodo 1 conectado (RSSI -45 dBm)
[+] Nodo 2 conectado (RSSI -52 dBm)
---- Estado de nodos ----
Nodo 1 | RSSI -46 dBm | hace 0 s | en rango
Nodo 2 | RSSI -93 dBm | hace 1 s | FUERA DE RANGO
```

### Parámetros de radio (iguales en central y nodos)
| Parámetro | Valor |
|---|---|
| Frecuencia | 915 MHz |
| Spreading Factor | 7 |
| Ancho de banda | 125 kHz |
| Sync Word | 0x5A |
| ID de red | 0xA7 |

### Valores que puedes ajustar (`central.ino`)
| Constante | Por defecto | Qué controla |
|---|---|---|
| `PIN_LED_ID1` / `PIN_LED_ID2` | 6 / 9 | Pines de los LEDs por nodo |
| `DURACION_DESTELLO_MS` | 150 | Duración del destello por mensaje |
| `RSSI_MINIMO` | −90 dBm | Distancia a la que se dispara la alarma |
| `TIEMPO_PERDIDO_MS` | 6000 | Tiempo sin mensajes para dar un nodo por perdido |

> Para más de 2 LEDs, agrega otro `PIN_LED_ID3` y copia el bloque `if (id == ...)` en `procesarPaquete()`.

---

## 🛠️ Problemas comunes
| Síntoma | Solución |
|---|---|
| El LED de un nodo no destella | Revisa la polaridad del LED y que el `ID_NODO` sea 1 o 2 |
| Ambos nodos encienden el mismo LED | Tienen el mismo `ID_NODO` |
| El nodo nunca se conecta | Revisa antenas y que frecuencia y Sync Word coincidan |
| La alarma suena estando cerca | Baja `RSSI_MINIMO` (ej. −100) |

---

## 📄 Documentación
Reporte completo: [`docs/Evaluativo_multimensaje_LoRa.pdf`](docs/Evaluativo_multimensaje_LoRa.pdf)
