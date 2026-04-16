"""
N4 — Storage (lorawan-site-survey)
===================================
Responsável por toda a escrita e leitura de dados no disco.
O N3 chama apenas `gravar_bruto()`.
O N5 chama `carregar_brutos()` e `gravar_processado()`.

Estrutura de diretórios criada automaticamente:
  data/
    raw/
      <device_id>.jsonl   — dados brutos, um JSON por linha, append permanente
    processed/
      <device_id>.csv     — dados processados pelo N5, append permanente

Formato de cada linha bruta (.jsonl):
  {"ts": "2025-04-15T10:23:01", "pkt": 42,
   "rssi": -85, "snr": 9.5, "sf": 7, "bw": 125, "cr": "4/5",
   "freq_mhz": 916.8, "f_cnt": 300, "gateway_id": "gw-abc",
   "ldr_raw": 1024, "voltage_v": 3.7}

Formato de cada linha processada (.csv):
  ts_sessao, device_id, n_pacotes, rssi_media, rssi_std, rssi_max, rssi_min,
  snr_media, snr_std, psr, ldr_media, voltage_media
"""

import json
import csv
import os
from datetime import datetime
from pathlib import Path

BASE_DIR       = Path("data")
RAW_DIR        = BASE_DIR / "raw"
PROCESSED_DIR  = BASE_DIR / "processed"

PROCESSED_HEADER = [
    "ts_sessao", "device_id", "n_pacotes",
    "rssi_media", "rssi_std", "rssi_max", "rssi_min",
    "snr_media", "snr_std",
    "psr",
    "ldr_media", "voltage_media",
]


def _garantir_diretorios():
    RAW_DIR.mkdir(parents=True, exist_ok=True)
    PROCESSED_DIR.mkdir(parents=True, exist_ok=True)


def _caminho_bruto(device_id: str) -> Path:
    nome = _sanitizar(device_id) + ".jsonl"
    return RAW_DIR / nome


def _caminho_processado(device_id: str) -> Path:
    nome = _sanitizar(device_id) + ".csv"
    return PROCESSED_DIR / nome


def _sanitizar(device_id: str) -> str:
    """Remove caracteres inválidos para nome de arquivo."""
    return "".join(c if c.isalnum() or c in "-_" else "_" for c in device_id)


def gravar_bruto(device_id: str, pkt: int, rssi: float, snr: float,
                 sf: int, bw: float, cr: str, freq_mhz: float,
                 f_cnt: int, gateway_id: str,
                 ldr_raw: int, voltage_v: float) -> Path:
    """
    Grava um pacote bruto recebido do N3 no arquivo JSONL do device.
    Retorna o caminho do arquivo gravado.
    """
    _garantir_diretorios()
    caminho = _caminho_bruto(device_id)

    registro = {
        "ts":         datetime.now().isoformat(timespec="seconds"),
        "pkt":        pkt,
        "rssi":       rssi,
        "snr":        round(snr, 2),
        "sf":         sf,
        "bw":         int(bw),
        "cr":         cr,
        "freq_mhz":   round(freq_mhz, 3),
        "f_cnt":      f_cnt,
        "gateway_id": gateway_id,
        "ldr_raw":    ldr_raw,
        "voltage_v":  round(voltage_v, 2),
    }

    with open(caminho, "a", encoding="utf-8") as f:
        f.write(json.dumps(registro) + "\n")

    return caminho


def carregar_brutos(device_id: str) -> list[dict]:
    """
    Lê todos os pacotes brutos de um device.
    Retorna lista de dicionários (pode ser vazia se arquivo não existe).
    """
    caminho = _caminho_bruto(device_id)
    if not caminho.exists():
        return []

    registros = []
    with open(caminho, "r", encoding="utf-8") as f:
        for n, linha in enumerate(f, 1):
            linha = linha.strip()
            if not linha:
                continue
            try:
                registros.append(json.loads(linha))
            except json.JSONDecodeError as e:
                print(f"[N4] Aviso: linha {n} de {caminho} inválida ({e}) — ignorada")

    return registros


def carregar_brutos_ultima_sessao(device_id: str, desde: str) -> list[dict]:
    """
    Lê apenas os pacotes gravados a partir de 'desde' (string ISO 8601).
    Útil para o N5 processar apenas a sessão atual sem reprocessar histórico.
    """
    todos = carregar_brutos(device_id)
    return [r for r in todos if r.get("ts", "") >= desde]


def gravar_processado(device_id: str, resultado: dict) -> Path:
    """
    Grava uma linha de resultado processado (vindo do N5) no CSV do device.
    'resultado' deve conter as chaves de PROCESSED_HEADER.
    Cria o arquivo com cabeçalho se não existir.
    Retorna o caminho do arquivo gravado.
    """
    _garantir_diretorios()
    caminho = _caminho_processado(device_id)
    novo = not caminho.exists()

    with open(caminho, "a", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=PROCESSED_HEADER,
                                extrasaction="ignore")
        if novo:
            writer.writeheader()
        writer.writerow({k: resultado.get(k, "") for k in PROCESSED_HEADER})

    return caminho


def listar_devices() -> list[str]:
    """Retorna lista de device_ids com dados brutos disponíveis."""
    _garantir_diretorios()
    return [p.stem for p in RAW_DIR.glob("*.jsonl")]


def resumo_storage() -> dict:
    """
    Retorna um resumo do estado do N4: devices conhecidos,
    contagem de pacotes brutos e processados por device.
    """
    devices = listar_devices()
    resumo = {}
    for dev in devices:
        brutos     = len(carregar_brutos(dev))
        proc_path  = _caminho_processado(dev)
        processados = 0
        if proc_path.exists():
            with open(proc_path, "r", encoding="utf-8") as f:
                processados = max(0, sum(1 for _ in f) - 1)   # -1 pelo header
        resumo[dev] = {"brutos": brutos, "processados": processados}
    return resumo
