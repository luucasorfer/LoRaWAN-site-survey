"""
N6 — Exibição (lorawan-site-survey)
=====================================
GUI Tkinter + Matplotlib, refresh de 800 ms.

Layout:
  Coluna esquerda (~300 px)
    ├── Seleção de device
    ├── Limiares configuráveis (RSSI excelente/ruim, PSR mínimo)
    └── Painel de desempenho (stats do N5)
  Área direita (~670 px)
    ├── Subplot 1 — RSSI em tempo real + linhas de limiar
    ├── Subplot 2 — SNR em tempo real
    ├── Subplot 3 — PSR acumulado
    └── Subplot 4 — LDR e Tensão

Uso:
  python Nivel6.py
  (N3 e N5 devem estar rodando em paralelo ou já haver dados em data/raw/)
"""

import tkinter as tk
from tkinter import ttk, messagebox
import matplotlib
matplotlib.use("TkAgg")
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg
from matplotlib.figure import Figure
import matplotlib.style as mpl_style

import N4_storage as N4
import N5

# ─── constantes ──────────────────────────────────────────────────────────────

REFRESH_MS     = 800     # intervalo de atualização da GUI
MAX_PONTOS     = 200     # máximo de pontos exibidos nos gráficos
JANELA_W       = 1020
JANELA_H       = 840
PAINEL_W       = 295
GRAFICO_X      = PAINEL_W + 15

# defaults de limiar alinhados ao lora-site-survey original
RSSI_EXCELENTE_DEFAULT = -70
RSSI_RUIM_DEFAULT      = -120
PSR_MINIMO_DEFAULT     = 85


# ─── helpers de cor de status ────────────────────────────────────────────────

def _cor_rssi(valor: float, exc: float, ruim: float) -> str:
    if valor >= exc:
        return "#1a7a3a"   # verde escuro
    if valor >= ruim:
        return "#b87c00"   # âmbar
    return "#c0392b"       # vermelho


def _cor_psr(valor: float, minimo: float) -> str:
    if valor >= 90:
        return "#1a7a3a"
    if valor >= minimo:
        return "#b87c00"
    return "#c0392b"


# ─── janela principal ────────────────────────────────────────────────────────

class AppN6:

    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title("LoRaWAN Site Survey — N6 Exibição")
        self.root.geometry(f"{JANELA_W}x{JANELA_H}")
        self.root.resizable(True, True)
        self.root.protocol("WM_DELETE_WINDOW", self._ao_fechar)

        self._historico: dict[str, list[dict]] = {}   # device_id → lista brutos
        self._ultimo_n:  dict[str, int]        = {}   # device_id → último n processado

        self._construir_painel_esquerdo()
        self._construir_area_grafico()
        self._atualizar()   # inicia loop de refresh

    # ─── painel esquerdo ─────────────────────────────────────────────────────

    def _construir_painel_esquerdo(self) -> None:
        esq = tk.Frame(self.root, bd=1, relief="sunken")
        esq.place(x=5, y=5, width=PAINEL_W, height=JANELA_H - 15)
        self._frame_esq = esq

        # --- seleção de device ---
        tk.Label(esq, text="LoRaWAN Site Survey", font=("Arial", 13, "bold"),
                 fg="#2c3e50").place(x=10, y=8)

        tk.Label(esq, text="Device:", font=("Arial", 10)).place(x=10, y=38)
        self._var_device = tk.StringVar(value="(aguardando...)")
        self._combo_device = ttk.Combobox(esq, textvariable=self._var_device,
                                          width=22, state="readonly",
                                          font=("Arial", 10))
        self._combo_device.place(x=10, y=58)
        self._combo_device.bind("<<ComboboxSelected>>", self._ao_trocar_device)

        sep1 = ttk.Separator(esq, orient="horizontal")
        sep1.place(x=5, y=90, width=PAINEL_W - 10)

        # --- limiares ---
        tk.Label(esq, text="Limiares", font=("Arial", 11, "bold"),
                 fg="#2c3e50").place(x=10, y=100)

        def _campo_limiar(label, y, default):
            tk.Label(esq, text=label, font=("Arial", 10)).place(x=10, y=y)
            var = tk.StringVar(value=str(default))
            e = tk.Entry(esq, textvariable=var, width=8,
                         font=("Arial", 10), justify="right")
            e.place(x=200, y=y - 2)
            return var

        self._var_rssi_exc  = _campo_limiar("RSSI excelente ≥ (dBm)",
                                             125, RSSI_EXCELENTE_DEFAULT)
        self._var_rssi_ruim = _campo_limiar("RSSI ruim ≤ (dBm)",
                                             150, RSSI_RUIM_DEFAULT)
        self._var_psr_min   = _campo_limiar("PSR mínimo ≥ (%)",
                                             175, PSR_MINIMO_DEFAULT)

        sep2 = ttk.Separator(esq, orient="horizontal")
        sep2.place(x=5, y=205, width=PAINEL_W - 10)

        # --- painel de desempenho ---
        tk.Label(esq, text="Desempenho da rede", font=("Arial", 11, "bold"),
                 fg="#2c3e50").place(x=10, y=215)

        def _stat_label(texto_fixo, y):
            tk.Label(esq, text=texto_fixo,
                     font=("Arial", 10), fg="#555").place(x=10, y=y)
            var = tk.StringVar(value="—")
            lbl = tk.Label(esq, textvariable=var,
                           font=("Arial", 11, "bold"), fg="#222")
            lbl.place(x=160, y=y - 1)
            return var, lbl

        self._sv_rssi_media,  self._lbl_rssi_media  = _stat_label("RSSI média",    245)
        self._sv_rssi_std,    self._lbl_rssi_std     = _stat_label("RSSI σ",        270)
        self._sv_rssi_max,    self._lbl_rssi_max     = _stat_label("RSSI máx",      295)
        self._sv_rssi_min,    self._lbl_rssi_min     = _stat_label("RSSI mín",      320)
        self._sv_snr_media,   self._lbl_snr_media    = _stat_label("SNR média",     350)
        self._sv_psr,         self._lbl_psr          = _stat_label("PSR",           375)
        self._sv_n_pacotes,   self._lbl_n_pacotes    = _stat_label("Pacotes",       400)
        self._sv_ldr_media,   self._lbl_ldr_media    = _stat_label("LDR médio",     430)
        self._sv_voltage,     self._lbl_voltage      = _stat_label("Tensão média",  455)

        sep3 = ttk.Separator(esq, orient="horizontal")
        sep3.place(x=5, y=485, width=PAINEL_W - 10)

        # --- indicador de falha ---
        tk.Label(esq, text="Diagnóstico", font=("Arial", 11, "bold"),
                 fg="#2c3e50").place(x=10, y=495)

        self._sv_falha_rssi = tk.StringVar(value="RSSI: —")
        self._sv_falha_psr  = tk.StringVar(value="PSR:  —")
        self._lbl_falha_rssi = tk.Label(esq, textvariable=self._sv_falha_rssi,
                                        font=("Arial", 10, "bold"), fg="#888")
        self._lbl_falha_rssi.place(x=10, y=520)
        self._lbl_falha_psr  = tk.Label(esq, textvariable=self._sv_falha_psr,
                                        font=("Arial", 10, "bold"), fg="#888")
        self._lbl_falha_psr.place(x=10, y=545)

        sep4 = ttk.Separator(esq, orient="horizontal")
        sep4.place(x=5, y=575, width=PAINEL_W - 10)

        # --- status e pacotes ---
        self._sv_status = tk.StringVar(value="Aguardando dados...")
        tk.Label(esq, textvariable=self._sv_status,
                 font=("Arial", 10), fg="#555",
                 wraplength=PAINEL_W - 20, justify="left").place(x=10, y=585)

    # ─── área de gráfico ─────────────────────────────────────────────────────

    def _construir_area_grafico(self) -> None:
        frame_g = tk.Frame(self.root, bd=1, relief="sunken")
        frame_g.place(x=GRAFICO_X, y=5,
                      width=JANELA_W - GRAFICO_X - 5,
                      height=JANELA_H - 15)

        mpl_style.use("ggplot")
        self._fig = Figure(figsize=(8.5, 9.0), facecolor="white")
        self._canvas = FigureCanvasTkAgg(self._fig, master=frame_g)
        self._canvas.get_tk_widget().pack(side=tk.TOP, fill=tk.BOTH, expand=True)

    # ─── helpers de limiar ───────────────────────────────────────────────────

    def _ler_limiar(self, var: tk.StringVar, default: float) -> float:
        try:
            return float(var.get())
        except ValueError:
            return default

    def _limiares(self) -> tuple[float, float, float]:
        exc  = self._ler_limiar(self._var_rssi_exc,  RSSI_EXCELENTE_DEFAULT)
        ruim = self._ler_limiar(self._var_rssi_ruim, RSSI_RUIM_DEFAULT)
        pmin = self._ler_limiar(self._var_psr_min,   PSR_MINIMO_DEFAULT)
        return exc, ruim, pmin

    # ─── atualização periódica ───────────────────────────────────────────────

    def _atualizar(self) -> None:
        try:
            self._ciclo()
        except Exception as exc:
            self._sv_status.set(f"Erro: {exc}")
        finally:
            self.root.after(REFRESH_MS, self._atualizar)

    def _ciclo(self) -> None:
        # 1. Atualizar lista de devices no combobox
        devices = sorted(N4.listar_devices())
        valores_atuais = list(self._combo_device["values"])
        if devices != valores_atuais:
            self._combo_device["values"] = devices
            if devices and self._var_device.get() not in devices:
                self._var_device.set(devices[0])

        dev = self._var_device.get()
        if not dev or dev == "(aguardando...)":
            self._sv_status.set("Aguardando dados do N3...")
            return

        # 2. Carregar dados brutos do N4
        brutos = N4.carregar_brutos(dev)
        n = len(brutos)
        if n == 0:
            self._sv_status.set(f"[{dev}] Sem pacotes.")
            return

        # 3. Rodar N5 apenas quando há novos pacotes
        if self._ultimo_n.get(dev, 0) != n:
            N5.processar_device(dev)
            self._ultimo_n[dev] = n

        # 4. Recortar para MAX_PONTOS mais recentes
        janela = brutos[-MAX_PONTOS:]
        xs     = list(range(1, len(janela) + 1))

        rssi_vals = [r["rssi"]    for r in janela]
        snr_vals  = [r["snr"]     for r in janela]
        ldr_vals  = [r["ldr_raw"] for r in janela]
        v_vals    = [r["voltage_v"] for r in janela]

        # PSR acumulado ponto a ponto
        psr_serie = []
        for k in range(1, len(janela) + 1):
            psr_serie.append(N5.calcular_psr(janela[:k]))

        # 5. Obter estatísticas do N5 para o painel
        r = N5.processar_device(dev)
        exc, ruim, pmin = self._limiares()
        self._atualizar_painel(r, exc, ruim, pmin, n)

        # 6. Redesenhar gráficos
        self._desenhar_graficos(xs, rssi_vals, snr_vals,
                                psr_serie, ldr_vals, v_vals,
                                exc, ruim)

        self._sv_status.set(
            f"[{dev}]  {n} pacotes  |  "
            f"última: {janela[-1].get('ts','?')}"
        )

    # ─── atualizar painel de desempenho ──────────────────────────────────────

    def _atualizar_painel(self, r: dict | None,
                          exc: float, ruim: float, pmin: float,
                          n_total: int) -> None:
        if r is None:
            for sv in (self._sv_rssi_media, self._sv_rssi_std,
                       self._sv_rssi_max,   self._sv_rssi_min,
                       self._sv_snr_media,  self._sv_psr,
                       self._sv_ldr_media,  self._sv_voltage):
                sv.set("—")
            self._sv_n_pacotes.set(str(n_total))
            return

        rssi_m = r["rssi_media"]
        psr_v  = r["psr"]

        self._sv_rssi_media.set(f"{rssi_m:+.1f} dBm")
        self._sv_rssi_std.set(f"± {r['rssi_std']:.1f} dBm")
        self._sv_rssi_max.set(f"{r['rssi_max']:+.1f} dBm")
        self._sv_rssi_min.set(f"{r['rssi_min']:+.1f} dBm")
        self._sv_snr_media.set(f"{r['snr_media']:+.1f} dB")
        self._sv_psr.set(f"{psr_v:.1f} %")
        self._sv_n_pacotes.set(str(r["n_pacotes"]))
        self._sv_ldr_media.set(f"{r['ldr_media']:.0f}")
        self._sv_voltage.set(f"{r['voltage_media']:.3f} V")

        # colorir RSSI
        cor_rssi = _cor_rssi(rssi_m, exc, ruim)
        self._lbl_rssi_media.config(fg=cor_rssi)
        self._lbl_rssi_std.config(fg=cor_rssi)
        self._lbl_rssi_max.config(fg=cor_rssi)
        self._lbl_rssi_min.config(fg=cor_rssi)

        # colorir PSR
        cor_psr = _cor_psr(psr_v, pmin)
        self._lbl_psr.config(fg=cor_psr)

        # diagnóstico
        if rssi_m >= exc:
            self._sv_falha_rssi.set("RSSI: Excelente")
            self._lbl_falha_rssi.config(fg="#1a7a3a")
        elif rssi_m >= ruim:
            self._sv_falha_rssi.set("RSSI: Satisfatório")
            self._lbl_falha_rssi.config(fg="#b87c00")
        else:
            self._sv_falha_rssi.set("RSSI: Ruim")
            self._lbl_falha_rssi.config(fg="#c0392b")

        if psr_v >= 90:
            self._sv_falha_psr.set("PSR: Ótimo")
            self._lbl_falha_psr.config(fg="#1a7a3a")
        elif psr_v >= pmin:
            self._sv_falha_psr.set("PSR: Aceitável")
            self._lbl_falha_psr.config(fg="#b87c00")
        else:
            self._sv_falha_psr.set("PSR: Ruim")
            self._lbl_falha_psr.config(fg="#c0392b")

    # ─── desenhar gráficos ────────────────────────────────────────────────────

    def _desenhar_graficos(self, xs,
                           rssi_vals, snr_vals,
                           psr_serie, ldr_vals, v_vals,
                           exc: float, ruim: float) -> None:
        self._fig.clear()

        # --- subplot 1: RSSI ---
        ax1 = self._fig.add_subplot(411)
        ax1.plot(xs, rssi_vals, color="#2980b9", linewidth=1.2,
                 label="RSSI (dBm)")
        ax1.axhline(exc,  color="#1a7a3a", linestyle="--",
                    linewidth=0.9, label=f"Exc ≥ {exc:.0f}")
        ax1.axhline(ruim, color="#c0392b", linestyle="--",
                    linewidth=0.9, label=f"Ruim ≤ {ruim:.0f}")
        ax1.set_ylabel("RSSI (dBm)", fontsize=9)
        ax1.legend(loc="upper right", fontsize=7)
        ax1.tick_params(labelsize=8)

        # --- subplot 2: SNR ---
        ax2 = self._fig.add_subplot(412)
        ax2.plot(xs, snr_vals, color="#8e44ad", linewidth=1.2,
                 label="SNR (dB)")
        ax2.axhline(0, color="#888", linestyle=":", linewidth=0.8)
        ax2.set_ylabel("SNR (dB)", fontsize=9)
        ax2.legend(loc="upper right", fontsize=7)
        ax2.tick_params(labelsize=8)

        # --- subplot 3: PSR ---
        ax3 = self._fig.add_subplot(413)
        ax3.plot(xs, psr_serie, color="#27ae60", linewidth=1.2,
                 label="PSR (%)")
        ax3.set_ylim(-5, 105)
        ax3.set_ylabel("PSR (%)", fontsize=9)
        ax3.set_xlabel("Pacote", fontsize=9)
        ax3.legend(loc="lower right", fontsize=7)
        ax3.tick_params(labelsize=8)

        # --- subplot 4: LDR + tensão (eixo duplo) ---
        ax4  = self._fig.add_subplot(414)
        ax4b = ax4.twinx()
        ax4.plot(xs, ldr_vals,  color="#e67e22", linewidth=1.0,
                 label="LDR (raw)")
        ax4b.plot(xs, v_vals, color="#16a085", linewidth=1.0,
                  linestyle="--", label="Tensão (V)")
        ax4.set_ylabel("LDR (0–4095)", fontsize=9, color="#e67e22")
        ax4b.set_ylabel("Tensão (V)",  fontsize=9, color="#16a085")
        ax4.set_xlabel("Pacote",       fontsize=9)
        ax4.tick_params(labelsize=8)
        ax4b.tick_params(labelsize=8)

        lines1, labels1 = ax4.get_legend_handles_labels()
        lines2, labels2 = ax4b.get_legend_handles_labels()
        ax4.legend(lines1 + lines2, labels1 + labels2,
                   loc="upper right", fontsize=7)

        self._fig.subplots_adjust(
            left=0.10, right=0.93,
            top=0.97,  bottom=0.07,
            hspace=0.55,
        )
        self._canvas.draw()

    # ─── callbacks ───────────────────────────────────────────────────────────

    def _ao_trocar_device(self, _event=None) -> None:
        self._sv_status.set("Device alterado — aguardando próximo ciclo...")

    def _ao_fechar(self) -> None:
        if messagebox.askokcancel("Sair", "Deseja fechar o N6?"):
            self.root.destroy()


# ─── entry point ─────────────────────────────────────────────────────────────

if __name__ == "__main__":
    root = tk.Tk()
    AppN6(root)
    root.mainloop()
