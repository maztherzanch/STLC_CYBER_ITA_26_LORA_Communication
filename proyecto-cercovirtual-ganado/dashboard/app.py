"""
Cerco Virtual para Ganado - Dashboard local
===========================================
Lee la estación base (BastWAN) por el puerto serie, muestra los collares en
un mapa satelital en tiempo real (Flask + Server-Sent Events + Leaflet) y
permite enviar un nuevo cerco a los collares.

También guarda cada paquete recibido en registros/telemetria_AAAAMMDD.csv
(con RSSI, SNR y número de secuencia) para analizar el alcance.

Uso:
    pip install -r requirements.txt
    python app.py --listar                 # ver puertos disponibles
    python app.py --puerto COM5            # Windows
    python app.py --puerto /dev/ttyACM0    # Linux / macOS
    python app.py --sim                    # modo simulación, sin hardware
Luego abre http://127.0.0.1:5000
"""

import argparse
import csv
import json
import math
import os
import queue
import random
import sys
import threading
import time
from datetime import datetime

from flask import Flask, Response, jsonify, render_template, request

try:
    import serial
    from serial.tools import list_ports
except ImportError:  # permite usar --sim sin pyserial
    serial = None
    list_ports = None

# ---------------------------------------------------------------------------
# Configuración (debe coincidir con el firmware del collar)
# ---------------------------------------------------------------------------
IDS_COLLARES = [1, 2]
BANDA_ADVERTENCIA = 8.0
RADIO_MIN, RADIO_MAX = 10.0, 5000.0
SEPARACION_TX_S = 1.5      # pausa mínima entre comandos enviados por la base
REINTENTO_ACK_S = 4.0      # espera antes de reenviar un comando sin ACK
MAX_INTENTOS = 4
NOMBRES_ESTADO = {0: "Segura", 1: "Advertencia", 2: "Infracción", 3: "Sin GPS"}

# ---------------------------------------------------------------------------
# Estado compartido
# ---------------------------------------------------------------------------
lock = threading.Lock()
cerco = {"lat": 21.8790, "lon": -102.2580, "radio": 50.0, "banda": BANDA_ADVERTENCIA}
collares = {}          # id -> último estado y estadísticas
pendientes = {}        # id -> {"cmd", "intentos", "ultimo_envio"}
cola_tx = queue.Queue()
clientes = []          # colas de clientes SSE
info_conexion = {"conectado": False, "puerto": None}

DIR_REGISTROS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "registros")
CAMPOS_CSV = ["fecha_hora", "id", "lat", "lon", "distancia_m", "estado",
              "satelites", "seq", "rssi_dbm", "snr_db"]

app = Flask(__name__)


# ---------------------------------------------------------------------------
# Utilidades
# ---------------------------------------------------------------------------
def publicar(tipo, datos):
    """Envía un evento a todos los navegadores conectados."""
    mensaje = f"event: {tipo}\ndata: {json.dumps(datos)}\n\n"
    for q in list(clientes):
        try:
            q.put_nowait(mensaje)
        except queue.Full:
            pass


def log_sistema(texto):
    print(f"[{datetime.now():%H:%M:%S}] {texto}")
    publicar("sistema", {"msg": texto, "ts": time.time()})


def guardar_csv(fila):
    os.makedirs(DIR_REGISTROS, exist_ok=True)
    ruta = os.path.join(DIR_REGISTROS, f"telemetria_{datetime.now():%Y%m%d}.csv")
    nuevo = not os.path.exists(ruta)
    with open(ruta, "a", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=CAMPOS_CSV)
        if nuevo:
            w.writeheader()
        w.writerow(fila)


def comando_cerco(lat, lon, radio, destino):
    return f"SET_FENCE:{lat:.6f},{lon:.6f},{radio:.1f},{destino}"


# ---------------------------------------------------------------------------
# Procesamiento de líneas de la base
# ---------------------------------------------------------------------------
def procesar_linea(linea):
    if not linea:
        return
    if linea.startswith("#"):
        log_sistema(f"Base: {linea[1:]}")
        return
    if linea.startswith("TX,"):
        log_sistema(f"Enviado por LoRa: {linea[3:]}")
        return
    if not linea.startswith("RX,"):
        return

    partes = linea[3:].split(",")
    if len(partes) < 3:
        return
    try:
        rssi = int(float(partes[-2]))
        snr = float(partes[-1])
    except ValueError:
        return
    datos = partes[:-2]

    if datos[0] == "ACK" and len(datos) == 5:
        procesar_ack(datos, rssi, snr)
    elif len(datos) in (6, 7):
        procesar_telemetria(datos, rssi, snr)


def procesar_ack(datos, rssi, snr):
    try:
        cid = int(datos[1])
        lat, lon, radio = float(datos[2]), float(datos[3]), float(datos[4])
    except ValueError:
        return
    with lock:
        pendientes.pop(cid, None)
    publicar("ack", {"id": cid, "lat": lat, "lon": lon, "radio": radio,
                     "rssi": rssi, "snr": snr, "ts": time.time()})
    log_sistema(f"Collar {cid} confirmó el cerco ({radio:.0f} m), RSSI {rssi} dBm")


def procesar_telemetria(datos, rssi, snr):
    try:
        cid = int(datos[0])
        lat, lon, dist = float(datos[1]), float(datos[2]), float(datos[3])
        estado, sats = int(datos[4]), int(datos[5])
        seq = int(datos[6]) if len(datos) == 7 else None
    except ValueError:
        return

    ahora = time.time()
    with lock:
        c = collares.setdefault(cid, {"id": cid, "recibidos": 0, "seq_inicio": None,
                                      "seq_ultimo": None, "perdida_pct": 0.0})
        # Estadística de pérdida de paquetes con el número de secuencia
        if seq is not None:
            if c["seq_ultimo"] is None or seq < c["seq_ultimo"]:   # inicio o reinicio
                c["seq_inicio"], c["recibidos"] = seq, 0
            if c["seq_ultimo"] is None or seq != c["seq_ultimo"]:
                c["recibidos"] += 1
            c["seq_ultimo"] = seq
            esperados = c["seq_ultimo"] - c["seq_inicio"] + 1
            c["perdida_pct"] = round(100.0 * (1 - c["recibidos"] / esperados), 1)

        c.update({"lat": lat, "lon": lon, "dist": dist, "estado": estado,
                  "estado_txt": NOMBRES_ESTADO.get(estado, "?"), "sats": sats,
                  "seq": seq, "rssi": rssi, "snr": snr, "ts": ahora})
        copia = dict(c)

    publicar("telemetria", copia)
    guardar_csv({"fecha_hora": datetime.now().isoformat(timespec="seconds"),
                 "id": cid, "lat": lat, "lon": lon, "distancia_m": dist,
                 "estado": estado, "satelites": sats, "seq": seq,
                 "rssi_dbm": rssi, "snr_db": snr})
    if estado == 2:
        log_sistema(f"ALERTA: collar {cid} fuera del cerco ({dist:.1f} m)")


# ---------------------------------------------------------------------------
# Hilo de comunicación serie
# ---------------------------------------------------------------------------
def revisar_reintentos():
    """Reenvía los comandos de cerco que no han sido confirmados."""
    ahora = time.time()
    with lock:
        for cid, p in list(pendientes.items()):
            if ahora - p["ultimo_envio"] < REINTENTO_ACK_S:
                continue
            if p["intentos"] >= MAX_INTENTOS:
                pendientes.pop(cid)
                publicar("ack_fallido", {"id": cid})
                log_sistema(f"Collar {cid} no confirmó el cerco tras {MAX_INTENTOS} intentos")
                continue
            p["intentos"] += 1
            p["ultimo_envio"] = ahora
            cola_tx.put(p["cmd"])


def hilo_serial(puerto, baud):
    ultimo_tx = 0.0
    while True:
        try:
            with serial.Serial(puerto, baud, timeout=0.1) as ser:
                info_conexion.update(conectado=True, puerto=puerto)
                log_sistema(f"Conectado a la base en {puerto}")
                buffer = b""
                while True:
                    revisar_reintentos()
                    if time.time() - ultimo_tx >= SEPARACION_TX_S:
                        try:
                            cmd = cola_tx.get_nowait()
                            ser.write((cmd + "\n").encode("ascii"))
                            ultimo_tx = time.time()
                        except queue.Empty:
                            pass

                    buffer += ser.read(ser.in_waiting or 1)
                    while b"\n" in buffer:
                        linea, buffer = buffer.split(b"\n", 1)
                        procesar_linea(linea.decode("ascii", errors="replace").strip())
        except (serial.SerialException, OSError) as e:
            if info_conexion["conectado"]:
                log_sistema(f"Se perdió la conexión con la base: {e}")
            info_conexion.update(conectado=False)
            time.sleep(3)


# ---------------------------------------------------------------------------
# Modo simulación (para probar el dashboard sin hardware)
# ---------------------------------------------------------------------------
def hilo_simulacion():
    info_conexion.update(conectado=True, puerto="SIMULACION")
    log_sistema("Modo simulación activo")
    seqs = {1: 0, 2: 0}
    angulos = {1: 0.0, 2: math.pi}
    while True:
        # Atender comandos como si fueran collares
        try:
            cmd = cola_tx.get_nowait()
            procesar_linea("TX," + cmd)
            if cmd.startswith("SET_FENCE:"):
                lat, lon, radio, dest = cmd[10:].split(",")
                with lock:
                    cerco.update(lat=float(lat), lon=float(lon), radio=float(radio))
                time.sleep(0.5)
                procesar_linea(f"RX,ACK,{dest},{lat},{lon},{radio},-80,9.0")
        except queue.Empty:
            pass

        for cid in IDS_COLLARES:
            with lock:
                c_lat, c_lon, radio = cerco["lat"], cerco["lon"], cerco["radio"]
            angulos[cid] += 0.08 if cid == 1 else -0.05
            r = radio * (0.6 + 0.5 * math.sin(angulos[cid] * (1.3 if cid == 1 else 0.9)))
            dlat = r * math.cos(angulos[cid]) / 111320.0
            dlon = r * math.sin(angulos[cid]) / (111320.0 * math.cos(math.radians(c_lat)))
            banda = min(BANDA_ADVERTENCIA, radio / 2)
            estado = 2 if r > radio else 1 if r > radio - banda else 0
            rssi = int(-70 - r / 5 + random.uniform(-4, 4))
            if random.random() > 0.05:   # 5 % de pérdida simulada
                procesar_linea(f"RX,{cid},{c_lat + dlat:.6f},{c_lon + dlon:.6f},{r:.1f},"
                               f"{estado},{random.randint(6, 10)},{seqs[cid]},{rssi},"
                               f"{random.uniform(2, 10):.1f}")
            seqs[cid] += 1
        time.sleep(2)


# ---------------------------------------------------------------------------
# Rutas web
# ---------------------------------------------------------------------------
@app.route("/")
def index():
    with lock:
        inicial = {"cerco": cerco, "ids": IDS_COLLARES}
    return render_template("index.html", inicial=json.dumps(inicial))


@app.route("/api/estado")
def api_estado():
    with lock:
        return jsonify({"cerco": cerco, "collares": collares,
                        "pendientes": list(pendientes.keys()), "conexion": info_conexion})


@app.route("/api/cerco", methods=["POST"])
def api_cerco():
    d = request.get_json(silent=True) or {}
    try:
        lat, lon, radio = float(d["lat"]), float(d["lon"]), float(d["radio"])
        destino = int(d.get("destino", 0))
    except (KeyError, TypeError, ValueError):
        return jsonify({"ok": False, "error": "Datos incompletos o no numéricos"}), 400
    if not (-90 <= lat <= 90 and -180 <= lon <= 180):
        return jsonify({"ok": False, "error": "Coordenadas fuera de rango"}), 400
    if not (RADIO_MIN <= radio <= RADIO_MAX):
        return jsonify({"ok": False, "error": f"El radio debe estar entre {RADIO_MIN:.0f} y {RADIO_MAX:.0f} m"}), 400
    if destino != 0 and destino not in IDS_COLLARES:
        return jsonify({"ok": False, "error": "Collar desconocido"}), 400

    objetivos = IDS_COLLARES if destino == 0 else [destino]
    with lock:
        cerco.update(lat=lat, lon=lon, radio=radio)
        for cid in objetivos:
            cmd = comando_cerco(lat, lon, radio, cid)
            # Se envía uno por uno con ID para que cada collar confirme por separado
            pendientes[cid] = {"cmd": cmd, "intentos": 1, "ultimo_envio": time.time()}
            cola_tx.put(cmd)
    publicar("cerco", {**cerco, "pendientes": objetivos})
    return jsonify({"ok": True, "objetivos": objetivos})


@app.route("/api/ping", methods=["POST"])
def api_ping():
    cola_tx.put("PING")
    return jsonify({"ok": True})


@app.route("/eventos")
def eventos():
    q = queue.Queue(maxsize=500)
    clientes.append(q)

    def flujo():
        try:
            with lock:
                foto = {"cerco": cerco, "collares": collares,
                        "pendientes": list(pendientes.keys()), "conexion": info_conexion}
            yield f"event: snapshot\ndata: {json.dumps(foto)}\n\n"
            while True:
                try:
                    yield q.get(timeout=15)
                except queue.Empty:
                    yield ": keepalive\n\n"
        finally:
            if q in clientes:
                clientes.remove(q)

    return Response(flujo(), mimetype="text/event-stream",
                    headers={"Cache-Control": "no-cache", "X-Accel-Buffering": "no"})


# ---------------------------------------------------------------------------
def elegir_puerto():
    puertos = list(list_ports.comports())
    for p in puertos:
        texto = f"{p.device} {p.description} {p.manufacturer or ''}".lower()
        if any(k in texto for k in ("usb", "acm", "bastwan", "electronic cats")):
            return p.device
    return puertos[0].device if puertos else None


def main():
    ap = argparse.ArgumentParser(description="Dashboard del cerco virtual")
    ap.add_argument("--puerto", help="Puerto serie de la base (COM5, /dev/ttyACM0...)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--web", type=int, default=5000, help="Puerto web")
    ap.add_argument("--listar", action="store_true", help="Listar puertos serie y salir")
    ap.add_argument("--sim", action="store_true", help="Simular collares sin hardware")
    args = ap.parse_args()

    if args.sim:
        threading.Thread(target=hilo_simulacion, daemon=True).start()
    else:
        if serial is None:
            sys.exit("Falta pyserial: pip install pyserial")
        if args.listar:
            for p in list_ports.comports():
                print(f"{p.device:15} {p.description}")
            return
        puerto = args.puerto or elegir_puerto()
        if not puerto:
            sys.exit("No se encontró ningún puerto serie. Conecta la base o usa --puerto.")
        threading.Thread(target=hilo_serial, args=(puerto, args.baud), daemon=True).start()

    print(f"Dashboard en http://127.0.0.1:{args.web}")
    app.run(host="127.0.0.1", port=args.web, threaded=True, debug=False)


if __name__ == "__main__":
    main()
