//=======================================================================
//  CAMADA DE REDE — 3_NET.ino
//
//  Responsabilidades:
//    - Endereçamento LoRaWAN (porta de aplicação FPort)
//    - Verificação de disponibilidade do stack (OP_TXRXPEND)
//    - Entrega do payload ao stack LMIC para transmissão
//=======================================================================

// -----------------------------------------------------------------
//  Porta de aplicação LoRaWAN (FPort — definida em config.h)
// -----------------------------------------------------------------
#include "config.h"

// -----------------------------------------------------------------
//  Net_sendUplink(payload, len)
//  Entrega o payload à camada MAC (LMIC) para transmissão.
//  Verifica se há transmissão pendente antes de enfileirar.
//  Retorna true se o pacote foi aceito, false se estava pendente.
// -----------------------------------------------------------------
bool Net_sendUplink(uint8_t* payload, uint8_t len) {
    if (LMIC.opmode & OP_TXRXPEND) {
        Serial.println(F("[NET] TX pendente — uplink descartado neste ciclo"));
        return false;
    }

    // Uplink não confirmado (último parâmetro 0 = unconfirmed)
    LMIC_setTxData2(LORAWAN_FPORT, payload, len, 0);

    Serial.printf("[NET] Uplink enfileirado — %d byte(s) na porta %d\n",
                  len, LORAWAN_FPORT);
    return true;
}
