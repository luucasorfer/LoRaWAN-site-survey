import warnings
warnings.filterwarnings("ignore", category=DeprecationWarning)

import paho.mqtt.client as mqtt
import json
import time
import struct

from dotenv import load_dotenv
import os
load_dotenv()

import N4_storage as N4

app_id = os.getenv("APP_ID")
username = os.getenv("API_USERNAME")
api_key = os.getenv("API_KEY")

RECONNECT_DELAY_INITIAL = 2   # segundos
RECONNECT_DELAY_MAX     = 60  # segundos

pacote_id      = 0
reconnect_delay = RECONNECT_DELAY_INITIAL


def montar_payload_bytes(rssi, snr, sf, bw, cr_str, freq_mhz,
                         f_cnt, ldr_raw, voltage_v):
    """
    Monta o vetor lógico de 52 posições (alinhado ao lora-site-survey).

    Correções em relação à versão original:
      - RSSI e SNR são valores signed int8 (podem ser negativos).
        struct.pack('b', v) garante representação correta em 1 byte.
      - ldr_raw é uint16: armazenado em 2 bytes (big-endian) nas posições 13-14.
      - voltage_v×100 como uint8 em 1 byte na posição 15.
      - f_cnt como uint16 (2 bytes) nas posições 11-12 — suporta até 65535
        antes de rolar (wear leveling garante muito mais via NVS).
      - BW em kHz truncado corretamente com int().
    """
    buf = bytearray(52)

    # --- PHY ---
    buf[0]  = struct.pack('b', max(-128, min(127, int(rssi))))[0]   # RSSI signed
    buf[1]  = struct.pack('b', max(-128, min(127, int(snr * 10))))[0]  # SNR ×10, signed
    buf[2]  = 0   # TX RSSI — não disponível no uplink LoRaWAN
    buf[3]  = 0   # TX SNR  — não disponível no uplink LoRaWAN
    buf[4]  = int(sf) & 0xFF
    buf[5]  = int(bw) & 0xFF   # kHz (125, 250, 500 — cabe em 1 byte)
    buf[6]  = _cr_to_int(cr_str)
    buf[7]  = 14  # TxPower fixo (end device ABP não reporta)

    # --- MAC ---
    buf[8]  = 0   # intervalo de medidas (não parametrizável no lorawan-site-survey ainda)

    # --- NET ---
    buf[9]  = 1   # origem  (device index — futuro: mapear device_id → índice)
    buf[10] = 1   # destino (gateway index)

    # --- TRANSP ---
    # FCnt como uint16 big-endian → posições 11 e 12
    f_cnt_safe = int(f_cnt) & 0xFFFF
    buf[11] = (f_cnt_safe >> 8) & 0xFF   # byte alto
    buf[12] =  f_cnt_safe       & 0xFF   # byte baixo

    # --- GRANDEZAS ---
    # ldr_raw: uint16 big-endian → posições 13 e 14
    ldr_safe = int(ldr_raw) & 0xFFFF
    buf[13] = (ldr_safe >> 8) & 0xFF    # byte alto  (era descartado com & 0xFF)
    buf[14] =  ldr_safe       & 0xFF    # byte baixo

    # voltage_v × 100 → uint16 big-endian → posições 15 e 16
    # uint8 seria insuficiente: 3.7V × 100 = 370 > 255
    v_int = int(round(voltage_v * 100)) & 0xFFFF
    buf[15] = (v_int >> 8) & 0xFF   # byte alto
    buf[16] =  v_int       & 0xFF   # byte baixo

    # posições 16-51: reservadas (zeros)
    return buf


def _cr_to_int(cr_str):
    """Converte string de coding rate ('4/5', '4/6', ...) para inteiro."""
    mapping = {"4/5": 5, "4/6": 6, "4/7": 7, "4/8": 8}
    return mapping.get(str(cr_str), 5)


def montar_linha_texto(pacote_id, rssi, snr, sf, bw, cr, freq_mhz,
                       f_cnt, device_id, gateway_id, ldr_raw, voltage_v):
    """
    Formata a linha que será gravada em payload.txt.
    Campos alinhados com o vetor de 52 posições corrigido.
    """
    partes = [
        f"Pacote {pacote_id:04}",
        f"00: {rssi} dBm",
        f"01: {snr:.1f} dB",
        f"02: 0",
        f"03: 0",
        f"04: SF{sf}",
        f"05: {int(bw)} kHz",
        f"06: {cr}",
        f"07: {freq_mhz:.3f} MHz",
        f"08: 0",
        f"09: {device_id}",
        f"10: {gateway_id}",
        f"11-12: {f_cnt}",          # FCnt uint16 ocupa 2 posições
        f"13-14: {ldr_raw}",        # ldr_raw uint16 ocupa posições 13-14
        f"15-16: {voltage_v:.2f} V", # voltage_v uint16 ocupa posições 15-16
    ]
    for i in range(16, 52):
        partes.append(f"{i}: 0")

    return ", ".join(partes)


def on_connect(client, userdata, flags, rc):
    global reconnect_delay
    if rc == 0:
        reconnect_delay = RECONNECT_DELAY_INITIAL
        print(f"[MQTT] Conectado ao broker TTN (rc={rc})")
        client.subscribe(f"v3/{app_id}@ttn/devices/+/up")
        print(f"[MQTT] Assinando: v3/{app_id}@ttn/devices/+/up")
    else:
        print(f"[MQTT] Falha na conexão (rc={rc}) — tentando novamente em {reconnect_delay}s")


def on_disconnect(client, userdata, rc):
    """Reconexão automática com backoff exponencial."""
    global reconnect_delay
    if rc != 0:
        print(f"[MQTT] Desconectado inesperadamente (rc={rc}). Reconectando em {reconnect_delay}s...")
        time.sleep(reconnect_delay)
        reconnect_delay = min(reconnect_delay * 2, RECONNECT_DELAY_MAX)
        try:
            client.reconnect()
        except Exception as e:
            print(f"[MQTT] Erro ao reconectar: {e}")


def on_message(client, userdata, msg):
    global pacote_id
    pacote_id += 1

    print(f"\n[N3] Pacote {pacote_id:04} recebido:")

    try:
        payload_json = json.loads(msg.payload.decode())

        uplink      = payload_json.get("uplink_message", {})
        dados       = uplink.get("decoded_payload", {})
        rx_metadata = uplink.get("rx_metadata", [])
        settings    = uplink.get("settings", {})

        # --- PHY via rx_metadata ---
        if rx_metadata:
            rx          = rx_metadata[0]
            rssi        = rx.get("rssi", 0)
            snr         = rx.get("snr", 0.0)
            gateway_id  = rx.get("gateway_ids", {}).get("gateway_id", "N/A")
        else:
            rssi = snr = 0
            gateway_id = "N/A"

        lora_settings = settings.get("data_rate", {}).get("lora", {})
        sf       = lora_settings.get("spreading_factor", 0)
        bw       = lora_settings.get("bandwidth", 0) / 1000   # Hz → kHz
        cr       = lora_settings.get("coding_rate", "4/5")
        freq_mhz = int(settings.get("frequency", 0)) / 1_000_000

        device_id = payload_json.get("end_device_ids", {}).get("device_id", "N/A")
        f_cnt     = uplink.get("f_cnt", 0)

        # --- GRANDEZAS (decoder TTN) ---
        ldr_raw   = dados.get("ldr_raw",   0)
        # CORRIGIDO: campo é 'voltage_v' no decoder TTN, não 'voltage'
        voltage_v = dados.get("voltage_v", dados.get("voltage", 0.0))

        # --- Debug no terminal ---
        print(f"  RSSI={rssi} dBm  SNR={snr} dB  SF={sf}  BW={int(bw)}kHz  CR={cr}")
        print(f"  Freq={freq_mhz:.3f} MHz  Device={device_id}  FCnt={f_cnt}")
        print(f"  LDR={ldr_raw} (0–4095)  Tensão={voltage_v:.2f} V")

        # --- Montar vetor de 52 bytes (mantido para compatibilidade com lora-site-survey) ---
        buf = montar_payload_bytes(rssi, snr, sf, bw, cr, freq_mhz,
                                   f_cnt, ldr_raw, voltage_v)

        # --- N4: gravar dado bruto segregado por device_id ---
        caminho = N4.gravar_bruto(
            device_id=device_id,
            pkt=pacote_id,
            rssi=rssi, snr=snr,
            sf=sf, bw=bw, cr=cr, freq_mhz=freq_mhz,
            f_cnt=f_cnt, gateway_id=gateway_id,
            ldr_raw=ldr_raw, voltage_v=voltage_v,
        )
        print(f"  [N4] Gravado em {caminho} (append)")

    except Exception as e:
        print(f"[ERRO] ao processar pacote {pacote_id}: {e}")
        print(json.dumps(json.loads(msg.payload.decode()), indent=2))


def main():
    global pacote_id
    pacote_id = 0

    client = mqtt.Client()
    client.username_pw_set(username, api_key)
    client.on_connect    = on_connect
    client.on_disconnect = on_disconnect
    client.on_message    = on_message

    print(f"[N3] Conectando ao broker TTN (au1.cloud.thethings.network:1883)...")
    resumo = N4.resumo_storage()
    if resumo:
        print(f"[N4] Dados existentes: {resumo}")
    else:
        print("[N4] Nenhum dado bruto encontrado — iniciando coleta.")

    while True:
        try:
            client.connect("au1.cloud.thethings.network", 1883, keepalive=60)
            client.loop_forever()
        except KeyboardInterrupt:
            print("\n[N3] Encerrado pelo usuário.")
            break
        except Exception as e:
            print(f"[MQTT] Erro de conexão: {e}. Tentando em {reconnect_delay}s...")
            time.sleep(reconnect_delay)


if __name__ == "__main__":
    main()
