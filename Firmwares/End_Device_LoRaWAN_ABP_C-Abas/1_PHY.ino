//=======================================================================
//  CAMADA FÍSICA — 1_PHY.ino
//
//  Responsabilidades:
//    - Mapeamento dos pinos do RFM95 para a biblioteca LMIC
//    - Inicialização do LMIC (os_init / LMIC_reset)
//    - Configuração do canal único (916.8 MHz — AU915 canal 8)
//    - Parâmetros de rádio: SF, potência, ADR, link check
//=======================================================================

// -----------------------------------------------------------------
//  Mapeamento de pinos para a LMIC (usa constantes do arquivo principal)
// -----------------------------------------------------------------
const lmic_pinmap lmic_pins = {
    .nss  = NSS_PIN,
    .rxtx = LMIC_UNUSED_PIN,
    .rst  = RST_PIN,
    .dio  = { DIO0_PIN, DIO1_PIN, DIO2_PIN },
};

// -----------------------------------------------------------------
//  Phy_init()
//  Inicializa o stack LMIC e configura o canal único de operação.
//  Chamada uma vez no setup().
// -----------------------------------------------------------------
void Phy_init() {
    os_init();
    LMIC_reset();

    Phy_configChannel();

    Serial.println(F("[PHY] LMIC inicializado — 916.8 MHz, SF7, canal 8 (AU915)"));
}

// -----------------------------------------------------------------
//  Phy_configChannel()
//  Desabilita todos os 72 canais AU915 e reabilita apenas o canal 8
//  (916.8 MHz) para compatibilidade com gateway monocanal.
// -----------------------------------------------------------------

// -----------------------------------------------------------------
//  Phy_configChannel()
//  AU915 FSB 2 — canal 8 fixo (916.8 MHz uplink)
//  RX1: 923.3 MHz SF7 BW500 | RX2: 923.3 MHz SF12 BW500
//
//  O canal 8 do FSB2 (916.8 MHz) mapeia RX1 para 923.3 MHz,
//  que é exatamente o que o gateway SX1301 transmite no downlink.
//  Fixar um único canal garante previsibilidade no RX1.
// -----------------------------------------------------------------
void Phy_configChannel() {
    // Desabilita todos os 72 canais AU915
    for (int ch = 0; ch < 72; ch++) {
        LMIC_disableChannel(ch);
    }

    // Habilita APENAS o canal 8 = 916.8 MHz (FSB 2)
    // RX1 mapeado: 923.3 MHz SF7 BW500
    LMIC_enableChannel(8);

    // DR_SF7 / 125 kHz / 14 dBm
    LMIC_setDrTxpow(DR_SF7, 14);

    // ADR desabilitado — DR gerenciado manualmente
    LMIC_setAdrMode(0);

    // Link check desabilitado
    LMIC_setLinkCheckMode(0);

    // RX2: 923.3 MHz SF12 BW500 — padrão AU915
    LMIC.dn2Dr   = DR_SF12CR;
    LMIC.dn2Freq = 923300000;

    Serial.println(F("[PHY] Canal 8 fixo: TX=916.8 MHz | RX1=923.3 MHz SF7 | RX2=923.3 MHz SF12"));
}
