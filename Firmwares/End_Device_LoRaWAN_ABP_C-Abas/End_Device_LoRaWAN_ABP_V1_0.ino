/*
  End Device Tipo A - LoRaWAN — ABP (Activation By Personalization)
  Hardware: ESP32 Dev Module 30 pinos + RFM95
  Frequência: 916.8 MHz (AU915 canal 8, fixo)
  Modo: ABP, Classe A (Somente Uplinks, sem confirmação)

  Estrutura de camadas (inspirada no modelo MoT LoRa / EXP8):
    End_Device_LoRaWAN_ABP_V1_0.ino   → Inicialização, credenciais, setup/loop
    1_PHY.ino                         → Camada Física (rádio, canal, LMIC pin map)
    2_MAC.ino                         → Camada MAC (sessão ABP, evento LMIC, frame counter NVS)
    3_NET.ino                         → Camada de Rede (endereçamento, envio do pacote)
    4_TRANSP.ino                      → Camada de Transporte (contagem de uplinks)
    5_APP.ino                         → Camada de Aplicação (sensor LDR, montagem do payload)

  Bibliotecas requeridas:
    - MCCI LoRaWAN LMIC library (arduino-lmic by mcci-catena)
    - Preferences (built-in ESP32)
*/

//=======================================================================
//                     1 - Bibliotecas
//=======================================================================
#include <Arduino.h>
#include <SPI.h>

// Define ANTES de incluir a LMIC — habilita LMIC_setClockError()
// Sem isso a função é compilada como no-op e não tem efeito
#define LMIC_ENABLE_arbitrary_clock_error 1

#include <lmic.h>
#include <hal/hal.h>
#include <Preferences.h>   // ESP32 NVS — persiste o frame counter entre reinicializações

//=======================================================================
//                     2 - Mapeamento de Pinagem
//=======================================================================
// ---------- RFM95 via SPI ----------
#define SCK_PIN    5
#define MISO_PIN  19
#define MOSI_PIN  27
#define RST_PIN   14
#define NSS_PIN   18
#define DIO0_PIN  26
#define DIO1_PIN  35
#define DIO2_PIN  34

// ---------- Sensores e Atuadores ----------
#define LDR_PIN   36   // ADC1_CH0 — sensor LDR (pino VP)
// LEDs definidos em config.h: LED_VERMELHO_PIN, LED_AMARELO_PIN, LED_VERDE_PIN

//=======================================================================
//                     3 - Credenciais LoRaWAN ABP
//  Gere na TTN durante o registro do End Device.
//  Ordem dos bytes para a biblioteca LMIC: MSB primeiro.
//=======================================================================

// Endereço do dispositivo — Device Address (4 bytes)
static const u4_t DEVADDR = 0x260DFAC7;

// Network Session Key — 16 bytes, MSB primeiro
static const u1_t PROGMEM NWKSKEY[16] = {
    0x90,0x23,0xAC,0xB7,0x70,0x97,0x3E,0x4A,
    0xE2,0x99,0xDD,0xD5,0xC7,0xA2,0x1A,0x28,
};

// Application Session Key — 16 bytes, MSB primeiro
static const u1_t PROGMEM APPSKEY[16] = {
    0x0C,0x3A,0xE3,0x20,0x38,0x75,0x49,0x19,
    0x85,0xF2,0x49,0x11,0x09,0x99,0x9C,0xB4,
};

//=======================================================================
//                     4 - Constantes globais do projeto
//=======================================================================
#include "config.h"

//=======================================================================
//                     5 - Objeto de Job LMIC (global)
//=======================================================================
static osjob_t sendjob;

//=======================================================================
//                     6 - Stubs OTAA (requeridos pela LMIC mesmo em ABP)
//=======================================================================
void os_getArtEui(u1_t* buf) { memset(buf, 0, 8);  }
void os_getDevEui(u1_t* buf) { memset(buf, 0, 8);  }
void os_getDevKey(u1_t* buf) { memset(buf, 0, 16); }

//=======================================================================
//                     7 - Setup de Inicialização
//=======================================================================
void setup() {
    Serial.begin(115200);
    while (!Serial && millis() < 3000);

    Serial.println(F("\n=== End Device LoRaWAN ABP — Wear Leveling NVS ==="));
    Serial.printf("    Slots NVS : %u\n", NVS_SLOT_COUNT);
    Serial.printf("    Salva a cada: %u uplinks\n", FCNT_SAVE_EVERY);
    Serial.printf("    Vida útil estimada: ~%lu uplinks\n\n",
                  (unsigned long)NVS_SLOT_COUNT * 10000UL * FCNT_SAVE_EVERY);

    // LEDs
    pinMode(LED_VERMELHO_PIN, OUTPUT);
    pinMode(LED_AMARELO_PIN,  OUTPUT);
    pinMode(LED_VERDE_PIN,    OUTPUT);
    digitalWrite(LED_VERMELHO_PIN, LOW);
    digitalWrite(LED_AMARELO_PIN,  LOW);
    digitalWrite(LED_VERDE_PIN,    LOW);

    // Pisca verde para indicar inicialização
    digitalWrite(LED_VERDE_PIN, HIGH);
    delay(500);
    digitalWrite(LED_VERDE_PIN, LOW);

    // SPI para o RFM95
    SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, NSS_PIN);

    // ADC para o LDR
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    pinMode(LDR_PIN, INPUT);

    // Camada MAC — carrega frame counter do NVS
    Mac_loadFrameCounter();

    // Camada Física — inicializa LMIC e configura canal único
    Phy_init();

    // Compensação de erro de clock do ESP32
    // Abre a janela RX um pouco mais cedo para garantir que o
    // downlink seja capturado mesmo com desvio de timing
    LMIC_setClockError(MAX_CLOCK_ERROR * 80 / 100);  // 10% de margem
    Serial.printf("[SETUP] ClockError configurado: %u (MAX=%u)\n",
                  MAX_CLOCK_ERROR * 80 / 100, MAX_CLOCK_ERROR);

    // Camada MAC — configura sessão ABP e restaura FCnt no LMIC
    Mac_configSession();

    Serial.println(F("[SETUP] Iniciando primeiro uplink...\n"));

    // Primeiro uplink imediato via camada de Aplicação
    os_setCallback(&sendjob, App_send);
}

//=======================================================================
//                     8 - Loop Principal
//=======================================================================
void loop() {
    os_runloop_once();  // Delega toda a execução ao scheduler do LMIC
}
