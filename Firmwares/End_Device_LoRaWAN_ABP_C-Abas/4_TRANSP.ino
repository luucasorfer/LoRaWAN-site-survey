//=======================================================================
//  CAMADA DE TRANSPORTE — 4_TRANSP.ino
//
//  Responsabilidades:
//    - Contagem de uplinks transmitidos na sessão atual
//    - Controle do intervalo entre uplinks (agendamento via LMIC)
//    - Agendamento do próximo ciclo de transmissão
//=======================================================================

// -----------------------------------------------------------------
//  Variáveis de contagem da sessão atual (voláteis — resetam no boot)
// -----------------------------------------------------------------
static uint32_t transp_contadorUL = 0;

// -----------------------------------------------------------------
//  Transp_scheduleNextUplink()
//  Agenda o próximo uplink após TX_INTERVAL_MS milissegundos.
//  Chamada pela camada MAC ao receber EV_TXCOMPLETE.
// -----------------------------------------------------------------
void Transp_scheduleNextUplink() {
    transp_contadorUL++;
    Serial.printf("[TRANSP] Uplinks nesta sessão: %u\n", transp_contadorUL);
    Serial.printf("[TRANSP] Próximo uplink em %lu ms\n\n", TX_INTERVAL_MS);

    os_setTimedCallback(&sendjob,
        os_getTime() + ms2osticks(TX_INTERVAL_MS),
        App_send);
}
