#ifndef CONFIG_H
#define CONFIG_H

//=======================================================================
//  config.h — Constantes globais do projeto
//
//  Este arquivo é incluído pelos arquivos .ino que precisam das
//  constantes antes que o Arduino IDE finalize a concatenação.
//  Use: #include "config.h"
//=======================================================================

// -----------------------------------------------------------------
//  Intervalo de Uplink
// -----------------------------------------------------------------
#define TX_INTERVAL_MS  120000UL   // Intervalo entre uplinks em ms

// -----------------------------------------------------------------
//  NVS Wear Leveling — frame counter persistente
// -----------------------------------------------------------------
#define NVS_NAMESPACE   "lorawan"
#define NVS_SLOT_COUNT  100         // Slots rotativos no NVS
#define NVS_IDX_KEY     "fcnt_idx"  // Chave do índice atual no NVS
#define FCNT_SAVE_EVERY 10          // Salva FCnt a cada N uplinks

// -----------------------------------------------------------------
//  Porta de aplicação LoRaWAN (FPort)
// -----------------------------------------------------------------
#define LORAWAN_FPORT   1

// -----------------------------------------------------------------
//  LEDs — mesma nomenclatura do EXP8 (Kit PK-LoRa)
// -----------------------------------------------------------------
#define LED_VERMELHO_PIN  15   // TX / indicador de transmissão
#define LED_AMARELO_PIN    2   // Controlado por downlink (comando remoto)
#define LED_VERDE_PIN      4   // RX / indicador de inicialização

#endif // CONFIG_H
