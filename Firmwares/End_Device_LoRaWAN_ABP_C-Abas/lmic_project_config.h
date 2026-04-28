//=======================================================================
//  lmic_project_config.h
//
//  Arquivo de configuração da biblioteca MCCI LoRaWAN LMIC.
//  DEVE estar na mesma pasta do sketch (.ino) para ser lido
//  automaticamente pelo compilador.
//
//  Referência:
//    https://github.com/mcci-catena/arduino-lmic#configuration
//=======================================================================

// Seleciona a região AU915
#define CFG_au915 1

// Rádio SX1276 (RFM95)
#define CFG_sx1276_radio 1

// Desabilita beacon e ping (Classe A apenas — sem Classe B)
#define DISABLE_BEACONS
#define DISABLE_PING

// Reduz uso de RAM desabilitando join OTAA (usamos ABP)
#define DISABLE_JOIN

// Habilita tolerância de erro de clock
#define LMIC_ENABLE_arbitrary_clock_error 1

// Compensação de erro de clock do ESP32
// O ESP32 usa cristal de 40 MHz com desvio típico de ±10 ppm.
// Sem compensação o RX1 abre fora da janela e o downlink é perdido.
// Valor em PPM — aumentar se ainda perder downlinks.
#define LMIC_CLOCK_ERROR_PPM 1000

// Correção obrigatória para SX1276 (RFM95) receber em BW=500 kHz
// no AU915. Sem isso o rádio não demodula os downlinks RX1/RX2
// que usam BW500 nessa região.
// Ref: https://github.com/mcci-catena/arduino-lmic/issues/220
#define LMIC_ENABLE_SX1276_RX_DATARATE_QUIRK 1
