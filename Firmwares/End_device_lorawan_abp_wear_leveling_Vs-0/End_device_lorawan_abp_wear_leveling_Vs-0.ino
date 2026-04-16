/*
  End Device Tipo A - LoRaWAN — ABP (Activation By Personalization)
  Hardware: ESP32 Dev Module 30 pinos + RFM95
  Frequência: 916.8 MHz (AU915 canal 8, fixo)
  Modo: ABP, Classe A (Somente Uplinks, sem confirmação)

  Bibliotecas requeridas:
    - MCCI LoRaWAN LMIC library (arduino-lmic by mcci-catena)

  Chaves ABP fornecidos pelo Servidor de Rede - Network Server (TTN, Chirpstack, etc.)
  Sem procedimento de join — End device transmite imediatamente após o boot.
  Firmware desenvolvido para Gateways Monocanal LoRaWAN

  NVS Wear Leveling:
    O frame counter é salvo em 100 slots rotativos no NVS.
    A cada salvamento, usa-se o próximo slot no ciclo circular.
    Na leitura, percorre todos os slots e retorna o maior valor.
    Isso distribui as escritas e multiplica a vida útil da flash por ~100x.
    Com flash típica de 10.000 ciclos/célula e FCNT_SAVE_EVERY=10:
      - Sem wear leveling: ~100.000 uplinks por vida útil
      - Com wear leveling: ~10.000.000 uplinks por vida útil
*/

// Bibliotecas requeridas
#include <Arduino.h>
#include <SPI.h>
#include <lmic.h>
#include <hal/hal.h>
#include <Preferences.h>    // ESP32 NVS — Mantém o contador de Uplinks mesmo após reinicializações.
                            // Necessário para Servidor TTN não identificar o End device como impostor/ghost

// -----------------------------------------------------------------
//  MAPEAMENTO PINAGEM - RFM95 - ESP32 Dev Module Kit Vs.1
// -----------------------------------------------------------------
#define SCK_PIN   5
#define MISO_PIN  19
#define MOSI_PIN  27
#define RST_PIN   14
#define NSS_PIN   18
#define DIO0_PIN  26
#define DIO1_PIN  35
#define DIO2_PIN  34
#define LDR_PIN   36   // ADC1_CH0 — sensor LDR

#define LED_PIN  2


// -----------------------------------------------------------------
//  CREDENCIAIS LoRaWAN - tipo ABP
//  Gere na TTN - Network Server - durante o registro do End device.
//
//  IMPORTANTE - ordem dos bytes para Biblioteca LMIC:
//    DevAddr  — 4 bytes, MSB primeiro (conforme mostrado no registro)
//    NwkSKey  — 16 bytes, MSB primeiro
//    AppSKey  — 16 bytes, MSB primeiro
// -----------------------------------------------------------------

// Endereço do End Device - Device Address — 4 bytes
static const u4_t DEVADDR = 0x260DFAC7;
// 9451DCFFFF2CD3B0 => DevEUI
// Chave de Network Session Key — 16 bytes, MSB primeiro
static const u1_t PROGMEM NWKSKEY[16] = {
    0x90,0x23,0xAC,0xB7,0x70,0x97,0x3E,0x4A,
    0xE2,0x99,0xDD,0xD5,0xC7,0xA2,0x1A,0x28,
}; // 9023ACB770973E4AE299DDD5C7A21A28 // Obtido na TTN durante o registro


// Cheave de Application Session Key — 16 bytes, MSB primeiro
static const u1_t PROGMEM APPSKEY[16] = { 
    0x0C,0x3A,0xE3,0x20,0x38,0x75,0x49,0x19,
    0x85,0xF2,0x49,0x11,0x09,0x99,0x9C,0xB4,
}; // 0C3AE3203875491985F2491109999CB4 // Obtido na TTN durante o registro


// -----------------------------------------------------------------
//  LMIC - Mapeamento da pinagem para Biblioteca LMIC
// -----------------------------------------------------------------
const lmic_pinmap lmic_pins = {
    .nss  = NSS_PIN,
    .rxtx = LMIC_UNUSED_PIN,
    .rst  = RST_PIN,
    .dio  = { DIO0_PIN, DIO1_PIN, DIO2_PIN },
};

// -----------------------------------------------------------------
//  INTERVALOS de tempo entre UPLINK
// -----------------------------------------------------------------
#define TX_INTERVAL_MS  120000UL   // 30 seconds = 30000UL

// -----------------------------------------------------------------
//  CONTADOR DE UPLINKS PERSISTENTE — NVS com Wear Leveling
//
//  Estratégia: NVS_SLOT_COUNT slots rotativos no NVS.
//  A cada salvamento, usa o próximo slot circular.
//  Na leitura, percorre todos os slots e retorna o maior valor.
//  Isso distribui as escritas e multiplica a vida útil da flash
//  por NVS_SLOT_COUNT vezes.
//
//  Layout NVS (namespace "lorawan"):
//    "fcnt_00" … "fcnt_99"  → valores do frame counter (uint32)
//    "fcnt_idx"             → índice do último slot gravado (uint8)
//
//  End Device ABP DEVE salvar o frame counter persistentemente.
//  Se o contador for reiniciado abaixo do último valor visto pelo
//  servidor, o servidor irá descartar os pacotes silenciosamente
//  (proteção contra ataques de repetição).
// -----------------------------------------------------------------
Preferences prefs;
#define NVS_NAMESPACE     "lorawan"
#define NVS_SLOT_COUNT    100          // Número de slots rotativos
#define NVS_IDX_KEY       "fcnt_idx"   // Chave do índice atual
#define FCNT_SAVE_EVERY   10           // Salva a cada N uplinks (reduz desgaste)

static uint32_t fcntUp        = 0;
static uint32_t fcntSinceSave = 0;
static uint8_t  fcntSlotIdx   = 0;    // Slot atual na rotação (0 … NVS_SLOT_COUNT-1)

// Gera a chave NVS de um slot: "fcnt_00" … "fcnt_99"
static void slotKey(uint8_t idx, char* buf) {
    snprintf(buf, 12, "fcnt_%02u", (unsigned)(idx % NVS_SLOT_COUNT));
}

/*
 * loadFrameCounter()
 * Percorre todos os NVS_SLOT_COUNT slots e retorna o maior fcntUp
 * encontrado — valor mais recente mesmo após crash ou reset.
 * Também recupera fcntSlotIdx para retomar a rotação corretamente.
 */
void loadFrameCounter() {
    prefs.begin(NVS_NAMESPACE, false);

    uint32_t maxVal  = 0;
    uint8_t  maxSlot = 0;
    char     key[12];

    for (uint8_t i = 0; i < NVS_SLOT_COUNT; i++) {
        slotKey(i, key);
        uint32_t val = prefs.getUInt(key, 0);
        if (val > maxVal) {
            maxVal  = val;
            maxSlot = i;
        }
    }

    fcntUp = maxVal;

    // Tenta usar o índice persistido para desempate e continuidade
    uint8_t savedIdx = prefs.getUChar(NVS_IDX_KEY, (maxSlot + 1) % NVS_SLOT_COUNT);
    char    savedKey[12];
    slotKey(savedIdx, savedKey);

    // Usa savedIdx somente se o slot apontado contém o valor máximo
    if (prefs.getUInt(savedKey, 0) >= maxVal) {
        fcntSlotIdx = (savedIdx + 1) % NVS_SLOT_COUNT;
    } else {
        // Retoma a partir do slot seguinte ao que continha o máximo
        fcntSlotIdx = (maxSlot + 1) % NVS_SLOT_COUNT;
    }

    prefs.end();

    Serial.printf("[NVS] FCntUp restaurado: %u  |  Próximo slot: %u/%u\n",
                  fcntUp, fcntSlotIdx, NVS_SLOT_COUNT);
}

/*
 * saveFrameCounter(fcnt)
 * Grava fcnt no slot atual da rotação, persiste o índice e avança
 * para o próximo slot. Cada chamada usa uma célula de flash diferente.
 *
 * ATENÇÃO: chame sempre com (LMIC.seqnoUp + FCNT_SAVE_EVERY) para
 * criar uma margem de segurança em caso de crash antes do próximo save.
 */
void saveFrameCounter(uint32_t fcnt) {
    char key[12];
    slotKey(fcntSlotIdx, key);

    prefs.begin(NVS_NAMESPACE, false);
    prefs.putUInt(key,      fcnt);
    prefs.putUChar(NVS_IDX_KEY, fcntSlotIdx);
    prefs.end();

    Serial.printf("[NVS] FCnt %u → slot %u (%s)  |  Próximo: %u\n",
                  fcnt, fcntSlotIdx, key,
                  (fcntSlotIdx + 1) % NVS_SLOT_COUNT);

    fcntSlotIdx = (fcntSlotIdx + 1) % NVS_SLOT_COUNT;
}

// -----------------------------------------------------------------
//  OTAA stubs — requeridos pela LMIC mesmo quando usado ABP
// -----------------------------------------------------------------
void os_getArtEui(u1_t* buf) { memset(buf, 0, 8);  }
void os_getDevEui(u1_t* buf) { memset(buf, 0, 8);  }
void os_getDevKey(u1_t* buf) { memset(buf, 0, 16); }

// -----------------------------------------------------------------
//  GLOBAL
// -----------------------------------------------------------------
static osjob_t sendjob;

// -----------------------------------------------------------------
//  LÊ SENSOR — LDR (ADC 12-bits, Média de 8 amostras)
// -----------------------------------------------------------------
uint16_t readLDR() {
    uint32_t soma = 0;
    
    // leitura dummy (descarta primeira)
    analogRead(LDR_PIN);

    for (int i = 0; i < 8; i++) {
        soma += analogRead(LDR_PIN);
        delay(2);
    }
    return (uint16_t)(soma / 8);
}

// -----------------------------------------------------------------
//  Monta o PAYLOAD e Envia
// -----------------------------------------------------------------
void do_send(osjob_t* j) {
    if (LMIC.opmode & OP_TXRXPEND) {
        Serial.println(F("[TX] Pendente — pulando este ciclo"));
        return;
    }
    
    digitalWrite(LED_PIN, HIGH); // Turn the LED off
    // Lê o sensor LDR
    uint16_t ldrValue = readLDR();
    float    voltage  = (ldrValue / 4095.0f) * 3.3f;

    // 4-byte payload
    // Byte 0-1: LDR raw (uint16, big-endian)
    // Byte 2-3: Voltage * 100 como uint16
    uint8_t payload[4];
    payload[0] = (ldrValue >> 8) & 0xFF;
    payload[1] =  ldrValue       & 0xFF;
    uint16_t voltInt = (uint16_t)(voltage * 100.0f);
    payload[2] = (voltInt >> 8) & 0xFF;
    payload[3] =  voltInt       & 0xFF;
    
    digitalWrite(LED_PIN, LOW); // Turn the LED on
    // Uplink não confirmado na porta 1
    LMIC_setTxData2(1, payload, sizeof(payload), 0);

    Serial.println("-----------------------------------------------------------------");
    Serial.println(F("[TX] Pacote Enviado"));
    Serial.printf("[SENSOR] LDR raw:  %u (%.1f%%)  |  Voltage: %.3fV  |  FCnt: %u\n",
                  ldrValue, (ldrValue / 4095.0f) * 100.0f, voltage, LMIC.seqnoUp);
    Serial.println("-----------------------------------------------------------------");
}

// -----------------------------------------------------------------
//  LMIC - CALLBACK DE EVENTOS
// -----------------------------------------------------------------
void onEvent(ev_t ev) {
    switch (ev) {
        case EV_TXCOMPLETE:
            Serial.println(F("[LMIC] EV_TXCOMPLETE"));

            // Atualiza fcntUp com o valor atual do LMIC
            fcntUp = LMIC.seqnoUp;
            fcntSinceSave++;

            // Persiste a cada FCNT_SAVE_EVERY uplinks
            // Salva com margem (+FCNT_SAVE_EVERY) para cobrir possível crash
            // antes do próximo ciclo de salvamento
            if (fcntSinceSave >= FCNT_SAVE_EVERY) {
                saveFrameCounter(fcntUp + FCNT_SAVE_EVERY);
                fcntSinceSave = 0;
            }

            if (LMIC.txrxFlags & TXRX_ACK)
                Serial.println(F("  ACK recebido"));
            if (LMIC.dataLen)
                Serial.printf("  Downlink %d byte(s) na porta %d\n",
                              LMIC.dataLen, LMIC.frame[LMIC.dataBeg - 1]);

            // Agenda próximo uplink
            os_setTimedCallback(&sendjob,
                os_getTime() + ms2osticks(TX_INTERVAL_MS), do_send);
            break;

        case EV_TXSTART:
            Serial.println(F("[LMIC] EV_TXSTART"));
            break;

        case EV_RXSTART:
            // Dispara frequentemente — suprimido para manter serial limpo
            break;

        case EV_JOIN_FAILED:
        case EV_REJOIN_FAILED:
            // Não deve ocorrer em ABP — ignorado
            break;

        case EV_RESET:
            Serial.println(F("[LMIC] EV_RESET"));
            break;

        case EV_LINK_DEAD:
            Serial.println(F("[LMIC] EV_LINK_DEAD — verifique FCnt no servidor"));
            break;

        default:
            Serial.printf("[LMIC] Evento: %u\n", (unsigned)ev);
            break;
    }
}

// -----------------------------------------------------------------
//  CONFIGURAÇÃO DO CANAL — 916.8 MHz somente
//  AU915 canal 8 conforme Gateway Monocanal
// -----------------------------------------------------------------
void configureChannel() {
    // Desabilita todos os 72 canais AU915
    for (int ch = 0; ch < 72; ch++) {
        LMIC_disableChannel(ch);
    }
    // Reabilita somente canal 8 = 916.8 MHz
    LMIC_enableChannel(8);

    // SF7 / 125 kHz, 14 dBm — ajustar SF se necessário
    LMIC_setDrTxpow(DR_SF7, 14);

    // Desabilita ADR — DR gerenciado manualmente
    LMIC_setAdrMode(0);

    // Desabilita link check (requer downlinks para funcionar)
    LMIC_setLinkCheckMode(0);
}

// -----------------------------------------------------------------
//  SETUP
// -----------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    while (!Serial && millis() < 3000);
    Serial.println(F("\nEnd Device LoRaWAN ABP — Wear Leveling NVS"));
    Serial.printf("    Slots NVS: %u  |  Salva a cada: %u uplinks\n",
                  NVS_SLOT_COUNT, FCNT_SAVE_EVERY);
    Serial.printf("    Vida útil estimada: ~%lu uplinks\n\n",
                  (unsigned long)NVS_SLOT_COUNT * 10000UL * FCNT_SAVE_EVERY);

    pinMode(LED_PIN, OUTPUT);	
	digitalWrite(LED_PIN, HIGH); // Turn the LED on
    // Pinagem SPI para RFM95
    SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, NSS_PIN);

    // Configuração ADC para o LDR
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    pinMode(LDR_PIN, INPUT);

    // Carrega frame counter persistente (wear leveling)
    loadFrameCounter();

    // Inicializa LMIC
    os_init();
    LMIC_reset();

    // Aplica configuração de canal único
    configureChannel();

    // Configura sessão ABP
    uint8_t appskey[sizeof(APPSKEY)];
    uint8_t nwkskey[sizeof(NWKSKEY)];
    memcpy_P(appskey, APPSKEY, sizeof(APPSKEY));
    memcpy_P(nwkskey, NWKSKEY, sizeof(NWKSKEY));
    LMIC_setSession(0x1, DEVADDR, nwkskey, appskey);

    // Restaura o frame counter do NVS no LMIC
    LMIC.seqnoUp = fcntUp;
    Serial.printf("[ABP] Sessão configurada. DevAddr: 0x%08X  |  FCntUp: %u\n",
                  DEVADDR, LMIC.seqnoUp);

    // Salva imediatamente com margem de segurança
    saveFrameCounter(LMIC.seqnoUp + FCNT_SAVE_EVERY);

    Serial.println(F("[ABP] Iniciando envio de uplinks imediatamente...\n"));

    // Primeiro uplink imediato
    os_setCallback(&sendjob, do_send);
}

// -----------------------------------------------------------------
//  LOOP — delega ao scheduler do LMIC
// -----------------------------------------------------------------
void loop() {
    os_runloop_once();
}
