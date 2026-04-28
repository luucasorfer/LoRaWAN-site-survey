//=======================================================================
//  CAMADA MAC — 2_MAC.ino
//
//  Responsabilidades:
//    - Configuração da sessão ABP no LMIC (DEVADDR, NwkSKey, AppSKey)
//    - Callback de eventos LMIC (onEvent)
//    - Gerenciamento do frame counter (FCntUp) com wear leveling no NVS
//
//  Wear Leveling:
//    O FCntUp é salvo em NVS_SLOT_COUNT slots rotativos.
//    A cada salvamento, usa o próximo slot circular.
//    Na leitura, percorre todos os slots e retorna o maior valor.
//    Isso distribui as escritas, multiplicando a vida útil da flash
//    por ~NVS_SLOT_COUNT vezes.
//
//    Layout NVS (namespace "lorawan"):
//      "fcnt_00" … "fcnt_99"  → valores do frame counter (uint32)
//      "fcnt_idx"             → índice do último slot gravado (uint8)
//=======================================================================

// -----------------------------------------------------------------
//  Constantes NVS (definidas em config.h)
// -----------------------------------------------------------------
#include "config.h"

// -----------------------------------------------------------------
//  Variáveis de controle do frame counter
// -----------------------------------------------------------------
Preferences prefs;

static uint32_t fcntUp        = 0;
static uint32_t fcntSinceSave = 0;
static uint8_t  fcntSlotIdx   = 0;  // Slot atual na rotação

// -----------------------------------------------------------------
//  Gera a chave NVS de um slot: "fcnt_00" … "fcnt_99"
// -----------------------------------------------------------------
static void Mac_slotKey(uint8_t idx, char* buf) {
    snprintf(buf, 12, "fcnt_%02u", (unsigned)(idx % NVS_SLOT_COUNT));
}

// -----------------------------------------------------------------
//  Mac_loadFrameCounter()
//  Percorre todos os slots NVS e restaura o maior FCntUp encontrado.
//  Também recupera fcntSlotIdx para retomar a rotação corretamente.
//  Chamada uma vez no setup(), antes de Mac_configSession().
// -----------------------------------------------------------------
void Mac_loadFrameCounter() {
    prefs.begin(NVS_NAMESPACE, false);

    uint32_t maxVal  = 0;
    uint8_t  maxSlot = 0;
    char     key[12];

    for (uint8_t i = 0; i < NVS_SLOT_COUNT; i++) {
        Mac_slotKey(i, key);
        uint32_t val = prefs.getUInt(key, 0);
        if (val > maxVal) {
            maxVal  = val;
            maxSlot = i;
        }
    }

    fcntUp = maxVal;

    uint8_t savedIdx = prefs.getUChar(NVS_IDX_KEY, (maxSlot + 1) % NVS_SLOT_COUNT);
    char    savedKey[12];
    Mac_slotKey(savedIdx, savedKey);

    if (prefs.getUInt(savedKey, 0) >= maxVal) {
        fcntSlotIdx = (savedIdx + 1) % NVS_SLOT_COUNT;
    } else {
        fcntSlotIdx = (maxSlot + 1) % NVS_SLOT_COUNT;
    }

    prefs.end();

    Serial.printf("[MAC] FCntUp restaurado: %u  |  Próximo slot: %u/%u\n",
                  fcntUp, fcntSlotIdx, NVS_SLOT_COUNT);
}

// -----------------------------------------------------------------
//  Mac_saveFrameCounter(fcnt)
//  Grava fcnt no slot atual da rotação, persiste o índice e avança
//  para o próximo slot. Cada chamada usa uma célula de flash diferente.
//  Salva com margem (+FCNT_SAVE_EVERY) para cobrir possível crash
//  antes do próximo ciclo de salvamento.
// -----------------------------------------------------------------
void Mac_saveFrameCounter(uint32_t fcnt) {
    char key[12];
    Mac_slotKey(fcntSlotIdx, key);

    prefs.begin(NVS_NAMESPACE, false);
    prefs.putUInt(key,         fcnt);
    prefs.putUChar(NVS_IDX_KEY, fcntSlotIdx);
    prefs.end();

    Serial.printf("[MAC] FCnt %u → slot %u (%s)  |  Próximo: %u\n",
                  fcnt, fcntSlotIdx, key,
                  (fcntSlotIdx + 1) % NVS_SLOT_COUNT);

    fcntSlotIdx = (fcntSlotIdx + 1) % NVS_SLOT_COUNT;
}

// -----------------------------------------------------------------
//  Mac_configSession()
//  Configura a sessão ABP no LMIC com as credenciais do arquivo
//  principal e restaura o FCntUp salvo.
//  Chamada uma vez no setup(), após Mac_loadFrameCounter().
// -----------------------------------------------------------------
void Mac_configSession() {
    uint8_t appskey[sizeof(APPSKEY)];
    uint8_t nwkskey[sizeof(NWKSKEY)];
    memcpy_P(appskey, APPSKEY, sizeof(APPSKEY));
    memcpy_P(nwkskey, NWKSKEY, sizeof(NWKSKEY));

    LMIC_setSession(0x1, DEVADDR, nwkskey, appskey);

    // Restaura frame counter persistido
    LMIC.seqnoUp = fcntUp;

    Serial.printf("[MAC] Sessão ABP configurada. DevAddr: 0x%08X  |  FCntUp: %u\n",
                  DEVADDR, LMIC.seqnoUp);

    // Salva imediatamente com margem de segurança
    Mac_saveFrameCounter(LMIC.seqnoUp + FCNT_SAVE_EVERY);
}

// -----------------------------------------------------------------
//  onEvent() — Callback de eventos LMIC
//  Centraliza o tratamento de eventos do stack LoRaWAN.
//  Após TX completo, delega a próxima transmissão à camada de Transporte.
// -----------------------------------------------------------------
void onEvent(ev_t ev) {
    switch (ev) {

        case EV_TXCOMPLETE:
            Serial.println(F("[MAC] EV_TXCOMPLETE"));
            Serial.printf("[MAC] txrxFlags: 0x%02X | dataLen: %d | dataBeg: %d\n",
                          LMIC.txrxFlags, LMIC.dataLen, LMIC.dataBeg);

            // Atualiza FCntUp com o valor atual do LMIC
            fcntUp = LMIC.seqnoUp;
            fcntSinceSave++;

            // Persiste a cada FCNT_SAVE_EVERY uplinks
            if (fcntSinceSave >= FCNT_SAVE_EVERY) {
                Mac_saveFrameCounter(fcntUp + FCNT_SAVE_EVERY);
                fcntSinceSave = 0;
            }

            if (LMIC.txrxFlags & TXRX_ACK)
                Serial.println(F("[MAC] ACK recebido"));

            if (LMIC.dataLen) {
                uint8_t fport = LMIC.frame[LMIC.dataBeg - 1];
                Serial.printf("[MAC] Downlink %d byte(s) na porta %d\n",
                              LMIC.dataLen, fport);
                // Entrega o payload à camada de Aplicação para processamento
                App_receiveDownlink(fport,
                                    &LMIC.frame[LMIC.dataBeg],
                                    LMIC.dataLen);
            }

            // Agenda próximo uplink via camada de Transporte
            Transp_scheduleNextUplink();
            break;

        case EV_TXSTART:
            Serial.println(F("[MAC] EV_TXSTART"));
            break;

        case EV_RXSTART:
            // Força frequência de downlink para 916.8 MHz em ambas as janelas
            // O gateway ESP-sc-gway transmite downlinks em 916.8 MHz (mesma do uplink)
            // independentemente do que o TTN solicita. Esta correção alinha o end device
            // com o comportamento real do gateway.
            LMIC.freq = 916800000;
            Serial.printf("[MAC] EV_RXSTART — RX%d | freq forçada: 916.8 MHz | rps: 0x%02X\n",
                          (LMIC.txrxFlags & TXRX_DNW2) ? 2 : 1,
                          LMIC.rps);
            break;

        case EV_RESET:
            Serial.println(F("[MAC] EV_RESET"));
            break;

        case EV_LINK_DEAD:
            Serial.println(F("[MAC] EV_LINK_DEAD — verifique FCnt no servidor"));
            break;

        case EV_JOIN_FAILED:
        case EV_REJOIN_FAILED:
            // Não ocorre em ABP — ignorado
            break;

        default:
            Serial.printf("[MAC] Evento desconhecido: %u\n", (unsigned)ev);
            break;
    }
}
