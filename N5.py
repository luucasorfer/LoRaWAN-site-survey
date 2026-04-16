"""
N5 — Abstração (lorawan-site-survey)
======================================
Lê dados brutos do N4 e calcula estatísticas por device_id:
  - RSSI: média, desvio padrão, máximo, mínimo
  - SNR:  média, desvio padrão
  - PSR:  Packet Success Rate (% de pacotes sem lacunas no FCnt)
  - LDR:  média (grandeza de aplicação)
  - Tensão: média

Dois modos de uso:
  1. Loop contínuo (padrão): python Nivel5.py
       Recalcula a cada INTERVALO_S segundos para todos os devices,
       igual ao Nivel5.py do lora-site-survey original.

  2. Pontual (para o N6 ou testes): importar e chamar processar_device()
       from Nivel5 import processar_device, processar_todos

Saída: N4.gravar_processado() → data/processed/<device_id>.csv
"""

import sys
import time
import math
import numpy as np
from datetime import datetime

import N4_storage as N4

INTERVALO_S   = 5      # segundos entre recálculos no modo loop
N_MIN_PACOTES = 2      # mínimo de pacotes para calcular desvio padrão


# ─── cálculo de PSR ──────────────────────────────────────────────────────────

def calcular_psr(registros: list[dict]) -> float:
    """
    Packet Success Rate baseado no FCnt (frame counter).

    Estratégia: detecta lacunas na sequência de FCnt.
    Se FCnt cresce monotonicamente sem pulos → PSR = 100%.
    Cada pulo de N unidades conta como N-1 pacotes perdidos.

    Retorna valor entre 0.0 e 100.0 (percentual).
    """
    if len(registros) < 2:
        return 100.0

    f_cnts = [r["f_cnt"] for r in registros]

    # Ordenar por FCnt para resistir a chegadas fora de ordem
    f_cnts_sorted = sorted(f_cnts)

    recebidos  = len(f_cnts_sorted)
    esperados  = f_cnts_sorted[-1] - f_cnts_sorted[0] + 1

    if esperados <= 0:
        return 100.0

    psr = (recebidos / esperados) * 100.0
    return round(min(psr, 100.0), 2)


# ─── cálculo de estatísticas de uma lista numérica ───────────────────────────

def _stats(valores: list[float]) -> dict:
    """
    Retorna média, desvio padrão, máximo e mínimo.
    Desvio padrão retorna 0.0 se len < N_MIN_PACOTES.
    """
    arr = np.array(valores, dtype=float)
    n   = len(arr)

    media = float(np.mean(arr))
    std   = float(np.std(arr, ddof=1)) if n >= N_MIN_PACOTES else 0.0
    maximo = float(np.max(arr))
    minimo = float(np.min(arr))

    return {
        "media":  round(media,  2),
        "std":    round(std,    2),
        "max":    round(maximo, 2),
        "min":    round(minimo, 2),
    }


# ─── processamento de um device ──────────────────────────────────────────────

def processar_device(device_id: str,
                     desde: str | None = None) -> dict | None:
    """
    Calcula estatísticas para um device_id.

    Parâmetros:
      device_id : identificador do nó sensor
      desde     : string ISO 8601 opcional — processa apenas pacotes
                  com ts >= desde (útil para isolar uma sessão).
                  Se None, processa todos os pacotes acumulados.

    Retorna dicionário com as chaves de N4.PROCESSED_HEADER,
    ou None se não houver pacotes suficientes.
    """
    if desde:
        registros = N4.carregar_brutos_ultima_sessao(device_id, desde)
    else:
        registros = N4.carregar_brutos(device_id)

    n = len(registros)
    if n == 0:
        return None

    rssi_vals    = [r["rssi"]      for r in registros]
    snr_vals     = [r["snr"]       for r in registros]
    ldr_vals     = [r["ldr_raw"]   for r in registros]
    voltage_vals = [r["voltage_v"] for r in registros]

    rssi_s = _stats(rssi_vals)
    snr_s  = _stats(snr_vals)
    psr    = calcular_psr(registros)

    resultado = {
        "ts_sessao":     datetime.now().isoformat(timespec="seconds"),
        "device_id":     device_id,
        "n_pacotes":     n,
        "rssi_media":    rssi_s["media"],
        "rssi_std":      rssi_s["std"],
        "rssi_max":      rssi_s["max"],
        "rssi_min":      rssi_s["min"],
        "snr_media":     snr_s["media"],
        "snr_std":       snr_s["std"],
        "psr":           psr,
        "ldr_media":     round(float(np.mean(ldr_vals)),     2),
        "voltage_media": round(float(np.mean(voltage_vals)), 3),
    }

    N4.gravar_processado(device_id, resultado)
    return resultado


def processar_todos(desde: str | None = None) -> dict[str, dict]:
    """
    Processa todos os devices com dados brutos disponíveis.
    Retorna dict {device_id: resultado}.
    """
    devices     = N4.listar_devices()
    resultados  = {}

    for dev in devices:
        r = processar_device(dev, desde=desde)
        if r:
            resultados[dev] = r

    return resultados


# ─── modo loop contínuo ──────────────────────────────────────────────────────

def _imprimir_resultado(dev: str, r: dict) -> None:
    print(f"\n  [{dev}]")
    print(f"    Pacotes : {r['n_pacotes']}")
    print(f"    RSSI    : {r['rssi_media']:+.1f} dBm  "
          f"(σ={r['rssi_std']:.1f}  "
          f"max={r['rssi_max']:+.1f}  "
          f"min={r['rssi_min']:+.1f})")
    print(f"    SNR     : {r['snr_media']:+.1f} dB   (σ={r['snr_std']:.1f})")
    print(f"    PSR     : {r['psr']:.1f} %")
    print(f"    LDR     : {r['ldr_media']:.0f}  |  "
          f"Tensão: {r['voltage_media']:.3f} V")


def loop_continuo() -> None:
    print("[N5] Iniciado — modo loop contínuo")
    print(f"[N5] Recalculando a cada {INTERVALO_S}s  |  Ctrl+C para sair\n")

    while True:
        ts_ciclo = datetime.now().isoformat(timespec="seconds")
        resultados = processar_todos()

        if resultados:
            print(f"[N5] {ts_ciclo} — {len(resultados)} device(s) processado(s):")
            for dev, r in resultados.items():
                _imprimir_resultado(dev, r)
        else:
            devices_conhecidos = N4.listar_devices()
            if devices_conhecidos:
                print(f"[N5] {ts_ciclo} — aguardando pacotes suficientes "
                      f"({devices_conhecidos})...")
            else:
                print(f"[N5] {ts_ciclo} — nenhum dado bruto disponível ainda.")

        try:
            time.sleep(INTERVALO_S)
        except KeyboardInterrupt:
            print("\n[N5] Encerrado pelo usuário.")
            break


# ─── entry point ─────────────────────────────────────────────────────────────

if __name__ == "__main__":
    loop_continuo()
