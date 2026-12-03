# 📡 Práctica: Transmisión múltiple LoRa

Varios **nodos** LoRa transmiten de forma simultánea hacia una **central**, que los registra, vigila su señal y activa una alarma cuando alguno sale de rango. El enfoque de esta práctica es la transmisión de muchos nodos compartiendo el mismo canal.

```
 ┌────────┐
 │ Nodo 1 │ ──┐
 └────────┘   │   JOIN / BEAT      ┌─────────┐      🔔 Alarma (pin 5)
 ┌────────┐   ├──────────────────► │ Central │ ───► 💡 LED integrado
 │ Nodo 2 │ ──┤ ◄────────────────  └─────────┘      🖥️ Monitor Serie
 └────────┘   │       ACK
 ┌────────┐   │
 │ Nodo N │ ──┘   (hasta 10 nodos)
 └────────┘
```

---

## 📁 Estructura

```
practica-transmision-multiple/
├── central/
│   └── central.ino     # Registra nodos, mide RSSI y controla la alarma
├── nodo/
│   └── nodo.ino        # Se une a la central y manda latidos
├── docs/
│   └── Transmision_multiple_LoRa.pdf
└── README.md
```

---

## 🧰 Lo que necesitas

### Hardware
| Cantidad | Componente | Uso |
|---|---|---|
| 1 | BastWAN (Electronic Cats, RAK4260) con antena | Central |
| 1 o más | BastWAN con antena | Nodos |
| 1 | Buzzer activo o LED (+ resistencia 330 Ω) | Alarma en el **pin 5** de la central |

> El radio LoRa viene integrado en el módulo: no hay que cablear nada más.
> ⚠️ Nunca transmitas sin la antena conectada.

### Software
- **Arduino IDE** con la placa **"Electronic Cats SAMD Boards" → BastWAN**
- Librería **LoRa** de Sandeep Mistry (Gestor de librerías)

---

## 🚀 Cómo usarla

1. **Central:** sube `central/central.ino` a una placa y conecta el buzzer entre el **pin 5** y GND.
2. **Nodos:** abre `nodo/nodo.ino`, cambia `#define ID_NODO` (1, 2, 3...) y súbelo a cada placa.
   **El ID no se puede repetir.**
3. Abre el **Monitor Serie a 115200 baudios** en la central para ver el estado de cada nodo.
4. Aleja un nodo o desconéctalo: la alarma debe sonar.

**LED del nodo:** parpadea mientras busca a la central y queda **fijo** cuando se conecta.

---

## ⚙️ ¿Cómo funciona?

1. El nodo manda `JOIN` cada **3 s** hasta que la central responde con `ACK`.
2. Ya conectado, manda un latido (`BEAT`) cada **1 s**.
3. La central registra hasta **10 nodos** y suaviza su RSSI (intensidad de señal).
4. Un nodo queda **fuera de rango** si:
   - su RSSI está por debajo de **−90 dBm** en **3** lecturas seguidas, o
   - pasan **6 s** sin recibir latidos.
5. Vuelve a "dentro" cuando su señal supera **−87 dBm** (3 dB de histéresis).
6. Mientras haya algún nodo fuera de rango, el buzzer y el LED parpadean.

### Parámetros de radio (iguales en central y nodos)
| Parámetro | Valor |
|---|---|
| Frecuencia | 915 MHz |
| Spreading Factor | 7 |
| Ancho de banda | 125 kHz |
| Sync Word | 0x5A |
| ID de red | 0xA7 |

### Valores que puedes calibrar (`central.ino`)
| Constante | Por defecto | Qué controla |
|---|---|---|
| `RSSI_MINIMO` | −90 dBm | Distancia a la que se dispara la alarma |
| `LECTURAS_DEBILES` | 3 | Lecturas débiles seguidas antes de alarmar |
| `TIEMPO_PERDIDO_MS` | 6000 | Tiempo sin latidos para dar un nodo por perdido |
| `MAX_NODOS` | 10 | Nodos que puede registrar |

> Tip: para calibrar, coloca un nodo en el límite que quieras, mira el RSSI en el Monitor Serie y usa ese valor en `RSSI_MINIMO`.

---

## 🛠️ Problemas comunes
| Síntoma | Solución |
|---|---|
| El nodo nunca deja de parpadear | Revisa antenas y que frecuencia y Sync Word sean iguales en ambos códigos |
| Dos nodos se "pelean" | Tienen el mismo `ID_NODO`; cámbialo |
| La alarma suena estando cerca | Baja `RSSI_MINIMO` (ej. −100) |
| No aparece nada en el Monitor Serie | Verifica 115200 baudios y el puerto correcto |

---

## 📄 Documentación
Reporte completo: [`docs/Transmision_multiple_LoRa.pdf`](docs/Transmision_multiple_LoRa.pdf)
