//=======================================================================
//  CAMADA DE APLICAÇÃO — 5_APP.ino
//
//  Responsabilidades:
//    - Leitura do sensor LDR (ADC 12-bits, média de 8 amostras)
//    - Montagem do payload LoRaWAN de uplink (4 bytes)
//    - Processamento de downlinks recebidos (controle do LED amarelo)
//
//  Formato do payload de UPLINK (4 bytes, big-endian):
//    Bytes 0-1 : LDR raw (uint16) — valor ADC de 0 a 4095
//    Bytes 2-3 : Tensão * 100 (uint16) — ex: 3.30V → 330
//
//  Formato do payload de DOWNLINK (1 byte, FPort 2):
//    Byte 0 = 0x01 → Liga  LED_AMARELO_PIN (GPIO 2)
//    Byte 0 = 0x00 → Desliga LED_AMARELO_PIN (GPIO 2)
//=======================================================================

// -----------------------------------------------------------------
//  Estado do LED amarelo controlado por downlink
// -----------------------------------------------------------------
static bool app_ledAmarelo = false;

// -----------------------------------------------------------------
//  App_readLDR()
//  Lê o sensor LDR com média de 8 amostras para reduzir ruído.
//  A primeira leitura é descartada (settling time do ADC).
//  Retorna valor uint16 de 0 a 4095.
// -----------------------------------------------------------------
uint16_t App_readLDR() {
    uint32_t soma = 0;

    analogRead(LDR_PIN);  // leitura dummy — descarta primeira

    for (int i = 0; i < 8; i++) {
        soma += analogRead(LDR_PIN);
        delay(2);
    }
    return (uint16_t)(soma / 8);
}

// -----------------------------------------------------------------
//  App_receiveDownlink(fport, data, len)
//  Chamada pela camada MAC (onEvent) quando um downlink é recebido.
//  FPort 2 — Controle do LED amarelo:
//    data[0] = 0x01 → Liga  LED_AMARELO_PIN
//    data[0] = 0x00 → Desliga LED_AMARELO_PIN
// -----------------------------------------------------------------
void App_receiveDownlink(uint8_t fport, uint8_t* data, uint8_t len) {
    Serial.println(F("[APP] Downlink recebido"));
    Serial.printf("[APP] FPort: %d  |  Bytes:", fport);
    for (int i = 0; i < len; i++) Serial.printf(" %02X", data[i]);
    Serial.println();

    if (fport == 2 && len >= 1) {
        if (data[0] == 0x01) {
            app_ledAmarelo = true;
            digitalWrite(LED_AMARELO_PIN, HIGH);
            Serial.println(F("[APP] LED_AMARELO_PIN → LIGADO"));
        } else if (data[0] == 0x00) {
            app_ledAmarelo = false;
            digitalWrite(LED_AMARELO_PIN, LOW);
            Serial.println(F("[APP] LED_AMARELO_PIN → DESLIGADO"));
        } else {
            Serial.printf("[APP] Comando desconhecido: 0x%02X\n", data[0]);
        }
    } else {
        Serial.printf("[APP] FPort %d não tratado nesta versão\n", fport);
    }
}

// -----------------------------------------------------------------
//  App_send(osjob_t* j)
//  Ponto de entrada do ciclo de uplink.
//  Pisca LED vermelho durante a transmissão (padrão EXP8).
//  Lê o sensor, monta o payload e entrega à camada de Rede.
// -----------------------------------------------------------------
void App_send(osjob_t* j) {
    // Lê o sensor LDR
    uint16_t ldrValue = App_readLDR();
    float    voltage  = (ldrValue / 4095.0f) * 3.3f;

    // Monta payload de 4 bytes
    uint8_t payload[4];
    payload[0] = (ldrValue >> 8) & 0xFF;
    payload[1] =  ldrValue       & 0xFF;
    uint16_t voltInt = (uint16_t)(voltage * 100.0f);
    payload[2] = (voltInt >> 8) & 0xFF;
    payload[3] =  voltInt       & 0xFF;

    // Pisca LED vermelho indicando transmissão (padrão EXP8)
    digitalWrite(LED_VERMELHO_PIN, HIGH);

    // Log da camada de Aplicação
    Serial.println(F("---------------------------------------------------------"));
    Serial.println(F("[APP] Novo Uplink"));
    Serial.printf("[APP] LDR raw : %u (%.1f%%)  |  Tensão: %.3f V\n",
                  ldrValue,
                  (ldrValue / 4095.0f) * 100.0f,
                  voltage);
    Serial.printf("[APP] Payload : %02X %02X %02X %02X\n",
                  payload[0], payload[1], payload[2], payload[3]);
    Serial.printf("[APP] FCnt    : %u  |  LED Amarelo: %s\n",
                  LMIC.seqnoUp, app_ledAmarelo ? "LIGADO" : "DESLIGADO");
    Serial.println(F("---------------------------------------------------------"));

    // Entrega à camada de Rede
    Net_sendUplink(payload, sizeof(payload));

    digitalWrite(LED_VERMELHO_PIN, LOW);
}

/*
bytes do  mot:

--- PHY ---
00 -> RSSId
01 -> SNRd
02 -> RSSIu
03 -> SNRu
04 -> SF
05 -> BW
06 -> CR
07 -> TX Power
--- MAC ---
08 -> Intervalo de medidas
--- NET ---
09 -> Origem (End-Device)
10 -> Destino (Gateway)
--- TRANSP ---
11 -> Cont-PCT_Down-link
12 -> Cont-PCT_Up-link
--- Grandeza ---
13 -> Inteiro (LDR)
14 -> Resto (LDR)
--- Reservados ---
15 -> TBD
16 -> TBD
17 -> TBD
18 -> TBD
19 -> TBD
20 -> TBD
21 -> TBD
22 -> TBD
23 -> TBD
24 -> TBD
24 -> TBD
25 -> TBD
26 -> TBD
27 -> TBD
28 -> TBD
29 -> TBD
30 -> TBD
31 -> TBD
32 -> TBD
33 -> TBD
34 -> TBD
35 -> TBD
36 -> TBD
37 -> TBD
38 -> TBD
39 -> TBD
40 -> TBD
41 -> TBD
42 -> TBD
43 -> TBD
44 -> TBD
45 -> TBD
46 -> TBD
47 -> TBD
48 -> TBD
49 -> TBD
50 -> TBD
*/
