 # 📡 STLC_Cyber_LORA
Proyectos colectivos para el desarrollo de soluciones con LORA

Proyectos colectivos del **Instituto Tecnológico de Aguascalientes** para desarrollar soluciones con
**LoRa** (comunicación inalámbrica de largo alcance y bajo consumo) usando placas **BastWAN (RAK4260)**.

## 📂 Contenido

| Carpeta | Tipo | Descripción |
|---|---|---|
| [`practica-recepcion-multiple`](practica-recepcion-multiple/) | Práctica | Una central recibe a varios nodos y suena una alarma si alguno sale de rango |
| [`practica-transmision-multiple`](practica-transmision-multiple/) | Práctica | Varios nodos transmiten a la vez hacia una central que los monitorea |
| [`evaluativo-multimensaje`](evaluativo-multimensaje/) | Evaluativo | La central enciende un LED distinto según el nodo que transmite y vigila su rango |
| [`proyecto-cercovirtual-ganado`](proyecto-cercovirtual-ganado/) | Proyecto | Cerco virtual con collares GPS, estación base y dashboard web |

Cada carpeta tiene su propio **README** con materiales, conexiones, pasos de uso y solución de problemas,
además de una carpeta `docs/` con el reporte en PDF.

## 🧰 Requisitos generales
- **Placas:** BastWAN de Electronic Cats (módulo RAK4260, radio SX1276) con antena
- **Arduino IDE** con la placa **"Electronic Cats SAMD Boards" → BastWAN**
  (agrega la URL de tarjetas de Electronic Cats en *Preferencias* e instálala desde el *Gestor de tarjetas*)
- Librería **LoRa** de Sandeep Mistry
- Frecuencia de trabajo: **915 MHz** (banda ISM en México)

## 🚀 Inicio rápido
```bash
git clone <url-del-repositorio>
```
1. Entra a la carpeta de la práctica o proyecto que quieras probar.
2. Sigue los pasos de su README.

> ⚠️ Nunca enciendas una placa que transmite sin su antena conectada.
