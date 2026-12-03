# Cerco virtual para ganado: guía rápida

## 1. Conexiones del collar (lógica de 3.3 V)

| Componente | Pin del componente | Pin de la BastWAN |
|---|---|---|
| GPS NEO-6M | VCC | 3V |
| | GND | GND |
| | TX | RX (Serial1) |
| | RX | TX (Serial1) |
| Piezo **pasivo** | + | D12 (opcional: resistencia de 100 Ω en serie) |
| | − | GND |
| LED (simula el estímulo) | ánodo, con resistencia de 330 Ω | D11 |
| | cátodo | GND |
| Motor vibrador (opcional) | ver abajo | D11 mediante transistor |
| Batería LiPo 3.7 V | | conector JST de la BastWAN |

**Motor vibrador:** un pin del microcontrolador no da la corriente que pide un motor. Conéctalo con un transistor:

```
D11 ──[1 kΩ]── Base (2N2222)
               Emisor ── GND
               Colector ── Motor (−)
Motor (+) ── 3V o VBAT
Diodo 1N4148 en paralelo con el motor (cátodo hacia +)
```

Si usas un buzzer **activo** en lugar de uno pasivo, también conéctalo con un transistor, porque consume más corriente de la que da un pin.

Cualquier otro pin digital libre sirve: cambia `PIN_BUZZER` y `PIN_VIBRADOR` en `collar.ino`.

**Nunca transmitas sin la antena conectada**: puedes dañar el radio.

## 2. Perfil de radio equilibrado

| Parámetro | Valor | Por qué |
|---|---|---|
| SF | 9 | ~5 dB más de sensibilidad que SF7 (≈40 % más distancia con obstáculos) |
| BW | 125 kHz | Estándar; buena sensibilidad |
| CR | 4/5 | Mínima sobrecarga |
| Potencia | 17 dBm | Buen alcance sin gastar tanta batería como 20 dBm |
| Tiempo en el aire | ≈290 ms por paquete | Permite reportes cada 3 s con 2 collares |

Si en la prueba pierdes más del 10 % de los paquetes a la distancia que necesitas, sube `LORA_SF` a 10 en **los tres** programas. Si el enlace sobra, baja a SF7 para ahorrar batería.

## 3. Carga del firmware

1. Arduino IDE: instala el core de Electronic Cats (BastWAN) y las librerías **LoRa** (Sandeep Mistry) y **TinyGPSPlus**.
2. `collar.ino` con `ID_COLLAR 1` → primera placa. Cambia a `ID_COLLAR 2` → segunda placa. Al encender, el collar pita una vez (ID 1) o dos veces (ID 2).
3. `base.ino` → tercera placa. En el monitor serie (115200) debe aparecer `#BASE_LISTA,SF9,...`.
4. Si los collares envían pero no reciben comandos (o al revés), intercambia `RF_SWITCH_TX` y `RF_SWITCH_RX` en los tres programas.

## 4. Dashboard

```
cd dashboard
pip install -r requirements.txt
python app.py --sim                  # prueba sin hardware
python app.py --listar               # ver puertos
python app.py --puerto COM5          # con la base conectada
```

Abre http://127.0.0.1:5000. Haz clic en el mapa para elegir el centro, escribe el radio y pulsa "Enviar cerco". Cada collar confirma con un ACK; si no responde, el programa reintenta hasta 4 veces.

Cada paquete se guarda en `dashboard/registros/telemetria_AAAAMMDD.csv` con RSSI, SNR y número de secuencia.

## 5. Prueba de alcance

1. Coloca la base en un punto alto.
2. Camina con un collar y quédate 2 minutos en cada punto (≈100 m, ≈400 m, ≈1 km).
3. El dashboard muestra en vivo el RSSI y el **% de paquetes perdidos**; el CSV guarda todo para analizarlo después.
4. Criterio práctico: el enlace es bueno si el RSSI está por encima de unos −120 dBm y la pérdida es menor al 10 %.

## 6. Seguridad del animal

- En infracción, el estímulo dura 10 s, pausa 20 s, con un máximo de 3 ciclos. Se reinicia solo cuando el animal vuelve a la zona segura.
- Sin una posición GPS confiable (menos de 4 satélites, HDOP alto o datos viejos), el collar **no** activa ningún estímulo y reporta el estado 3.
- Un cambio de zona se confirma con 2 lecturas seguidas, con 2 m de histéresis, para que los saltos del GPS no disparen alarmas.
