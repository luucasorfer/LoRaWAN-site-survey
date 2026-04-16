# LoRaWAN-site-survey

Responsáveis: Lucas Fernandes

Este repositório apresenta uma descrição detalhada do desenvolvimento de um sistema embarcado com comunicação LoRaWAN e aferição de luminosidade e tensão de bateria. Todo o projeto foi desenvolvido com base no protocolo MoT e na metodologia TpM.

O objetivo desta documentação é detalhar o funcionamento técnico do sistema de forma didática. Buscamos garantir que engenheiros, desenvolvedores e profissionais interessados no projeto possam compreender com clareza a arquitetura e o fluxo de dados propostos, desde os fundamentos operacionais locais até as transmissões sem fio de longa distância via rede LoRaWAN.

---

## 1. O Exemplo Inicial: Coleta de Dados via USB Serial

Para compreender o funcionamento da arquitetura embarcada final, é recomendado iniciar a análise pela sua versão mais simplificada: a integração de um microcontrolador a um sensor referencial comunicando-se através de via física.

Nesta configuração de referência, um sensor de luminosidade (LDR) é conectado a uma porta analógica de um microcontrolador. O microcontrolador, por sua vez, estabelece comunicação direta com o sistema computacional através de um barramento USB convencional.

### A Estrutura de Informação em Bytes

A comunicação ocorre primariamente através de informações numéricas brutas, estruturadas em formato binário e agrupadas em **Bytes**, que representam a unidade fundamental de transmissão e comportam um número inteiro limitado à faixa de **0 a 255** (1 byte). Para valores maiores, são necessários **2 bytes** — como é o caso da leitura do LDR pelo ADC de 12 bits do ESP32, que resulta em amostragens de `0` (pouca luz) a `4095` (muita luz).

Uma vez que esses valores excedem a capacidade de armazenamento de um único byte, o firmware fragmenta o dado em **dois bytes distintos**:

- **Byte Inteiro (High Byte):** Formado pelo deslocamento dos 8 bits mais significativos. Exemplificando com a leitura ilustrativa de `2450`, obtém-se `2450 >> 8 = 9`.
- **Byte Resto (Low Byte):** Corresponde aos 8 bits menos significativos da mesma amostragem. Sendo assim, `2450 & 0xFF = 146`.

O microcontrolador submeterá ao pacote de transmissão unicamente os segmentos representados por `9` e `146`.

> **Exemplo Prático extraído do Firmware (End Device):**
>
> ```cpp
> // Captura o valor bruto do LDR (0 a 4095) — média de 8 amostras
> uint16_t ldrValue = readLDR();
>
> // Fragmenta em 2 bytes e aloca no pacote de envio
> payload[0] = (ldrValue >> 8) & 0xFF;  // Byte Inteiro (High Byte)
> payload[1] =  ldrValue       & 0xFF;  // Byte Resto   (Low Byte)
> ```

### A Dinâmica do Protocolo de Recebimento

O receptor efetua a operação algébrica inversa, deslocando o High Byte de volta para sua posição original e somando o Low Byte: `(9 << 8) | 146 = 2450`. Com este procedimento, o dado linear prévio absoluto de `2450` é reconstruído preservando seu valor de envio.

> **Exemplo Prático do Processo Reverso (Script em Python — N2&N3):**
>
> ```python
> # O decoder TTN reconstrói o valor via uplink_message.decoded_payload
> ldr_raw = dados.get("ldr_raw", 0)
>
> # Equivalente matemático da reconstituição
> ldr_raw = payload[0] * 256 + payload[1]
> ```

---

## 2. Estruturação do Pacote de 4 Bytes (Payload Over-the-Air)

O repositório prevê aferições de **Luminosidade** e **Tensão de Bateria** por meio do sensor **LDR** e do ADC interno do ESP32.

O payload transmitido pelo rádio LoRa é compacto e direto: um arranjo fechado de exatos **4 bytes** por uplink, contendo as duas grandezas medidas.

### A Estrutura Funcional do Pacote (Payload OTA)

Pacotes de dados funcionam como um formulário padronizado, onde cada informação tem seu lugar fixo e sequencial. Essa organização garante que os dados sejam lidos corretamente do outro lado, evitando que o servidor confunda a leitura de luminosidade com os valores de tensão.

### O Pacote de 4 Bytes

O modelo divide a estrutura em blocos de **2 bytes para cada grandeza medida**. O resultado é uma sequência de exatos `4 bytes` enviados por ciclo de leitura (`2 de Luminosidade, 2 de Tensão`):

1. **Luminosidade (2 bytes):**
   - **Byte 0 — High Byte:** Bits mais significativos da leitura ADC (0–4095).
   - **Byte 1 — Low Byte:** Bits menos significativos da leitura ADC.

2. **Tensão de Bateria (2 bytes):**
   Como valores de tensão possuem casas decimais (ex: `3.30 V`) e não podemos enviar números "quebrados" facilmente, multiplicamos o valor original por `100`. Assim, `3.30` se torna o número inteiro `330`.
   - **Byte 2 — High Byte:** Bits mais significativos de `voltage × 100`.
   - **Byte 3 — Low Byte:** Bits menos significativos de `voltage × 100`. Ao receber no servidor, o software divide por `100` para restaurar a casa decimal.

> **Exemplo Prático no Código Transmissor:**
>
> ```cpp
> // Lê o LDR e calcula a tensão proporcionalmente
> uint16_t ldrValue = readLDR();
> float    voltage  = (ldrValue / 4095.0f) * 3.3f;
>
> // Preenche o pacote com os 4 bytes
> uint8_t payload[4];
> payload[0] = (ldrValue >> 8) & 0xFF;           // LDR - byte alto
> payload[1] =  ldrValue       & 0xFF;           // LDR - byte baixo
> uint16_t voltInt = (uint16_t)(voltage * 100.0f);
> payload[2] = (voltInt >> 8) & 0xFF;            // Tensão×100 - byte alto
> payload[3] =  voltInt       & 0xFF;            // Tensão×100 - byte baixo
> ```
>
> Durante a recepção via Python, o decoder TTN reconstrói os valores originais:
>
> ```python
> ldr_raw   = dados.get("ldr_raw",   0)
> voltage_v = dados.get("voltage_v", 0.0)   # já dividido por 100 pelo decoder
> ```

---

## 3. Demandas Reais e Limites do Cabo USB

Esse sistema de envio contínuo para leitura instantânea de múltiplos pontos é bastante demandado em cenários reais, como é o caso do **monitoramento de ambientes industriais, agrícolas e prediais**. Sem controle remoto do ambiente, qualquer falha isolada no ciclo de leitura compromete a tomada de decisão.

### A Importância do Monitoramento Ininterrupto

Controlar de forma pontual luminosidade e tensão em cada nó é o que garante a continuidade operacional do sistema:

- **Luminosidade:** Permite identificar falhas em iluminação, exposição solar excessiva ou insuficiente, e automatizar circuitos de controle de luz.
- **Tensão de Bateria:** Indica o nível de carga do nó sensor em campo, permitindo manutenção preventiva antes que o dispositivo perca comunicação por falta de energia.

### Limitações Físicas (Cabo USB)

Embora conectar o ESP32 diretamente ao computador via cabo USB funcione perfeitamente em laboratório para avaliações de código, essa rota é inviável em instalações de campo pela barreira limitadora física:

- **Distância Curta de Funcionamento:** A transferência elétrica por cabos USB atenua rapidamente pela resistência. Se o nó sensor estiver além de **5 metros** do computador, a transferência de dados e energia corrompe as transmissões, ocorrendo travamentos na operação serial.
- **O Emaranhamento Problemático dos Fios:** Imagine conectar dezenas de nós sensores espalhados por galpões, fazendas ou estruturas urbanas com fios cruzados por toda parte, sujeitos a umidade, poda e movimentação.

Precisamos cortar as extensões cabeadas e cruzar os limites físicos do ambiente com maior alcance, transitando para redes autônomas sem fio.

---

## 4. Transição ao ESP32 em LoRaWAN via RFM95

Para substituir as conexões cabeadas, utilizamos a tecnologia **LoRa (Long Range)** com protocolo **LoRaWAN**. Seu transmissor tem consumo pífio comparado com outras tecnologias (como o Wi-Fi) e o alcance é muito maior, podendo chegar a centenas de metros em ambientes fechados e quilômetros em campo aberto. O módulo de rádio utilizado é o **RFM95**, operando em **916.8 MHz (AU915 canal 8)**.

### Dividindo o Sistema (O Nó e o Gateway)

A arquitetura é dividida em dois equipamentos principais que operam em conjunto de forma sem fio, garantindo a comunicação ao longo de toda a área monitorada:

1. **Nó Sensor (End Device):** Trata-se do equipamento fixado no ponto de coleta, alimentado por bateria. Ele é focado exclusivamente em ler os sensores e não possui conexão com fios de energia ou computadores. O Nó coleta os dados continuamente e os emite pelo ar via rádio LoRaWAN, despachando as informações para a rede TTN (The Things Network).
2. **Gateway LoRaWAN (Receptor Central):** É uma placa ESP32 com RFM95, instalada em local seguro e estático, conectada à internet. Ele não possui sensores voltados para o ambiente. Sua única função é operar como um "ouvinte", captando continuamente os pacotes de rádio que estão no ar e encaminhando-os via UDP Semtech para o servidor de rede TTN. A partir daí, o pipeline Python em N2→N6 consome os dados via MQTT e os processa.

### O Vetor Lógico de 52 Bytes (Compatibilidade com lora-site-survey)

Após receber os 4 bytes OTA do End Device, o módulo N2&N3 reconstrói e expande os dados para um **vetor lógico de 52 posições** — padrão compatível com a arquitetura lora-site-survey original. Esse vetor enriquece o payload com metadados de rádio (RSSI, SNR, SF, BW, CR) e de rede (origem, destino, FCnt), garantindo rastreabilidade completa de cada pacote.

#### Mapa Detalhado do Vetor Lógico (52 Posições)

| Posição (Byte) | Camada | Conteúdo e Função do Valor                                  |
| -------------- | ------ | ----------------------------------------------------------- |
| **00**         | PHY    | **RSSI** — intensidade do sinal recebido (dBm, signed int8) |
| **01**         | PHY    | **SNR** × 10 — relação sinal-ruído (signed int8)            |
| **02**         | PHY    | TX RSSI — não disponível no uplink LoRaWAN (fixo `0`)       |
| **03**         | PHY    | TX SNR — não disponível no uplink LoRaWAN (fixo `0`)        |
| **04**         | PHY    | **Spreading Factor** (ex: `7` para SF7)                     |
| **05**         | PHY    | **Bandwidth** em kHz (ex: `125` para 125 kHz)               |
| **06**         | PHY    | **Coding Rate** (ex: `5` = 4/5)                             |
| **07**         | PHY    | TxPower — fixo `14` dBm (ABP não reporta potência)          |
| **08**         | MAC    | Intervalo de medidas (reservado, fixo `0`)                  |
| **09**         | NET    | ID de Origem — índice do End Device                         |
| **10**         | NET    | ID de Destino — índice do Gateway                           |
| **11**         | TRANSP | **FCnt** — byte alto (High Byte) do frame counter uint16    |
| **12**         | TRANSP | **FCnt** — byte baixo (Low Byte) do frame counter uint16    |
| **13**         | APP    | **LDR raw** — byte alto (High Byte) da leitura ADC (0–4095) |
| **14**         | APP    | **LDR raw** — byte baixo (Low Byte) da leitura ADC          |
| **15**         | APP    | **Tensão** × 100 — byte alto (High Byte) da tensão uint16   |
| **16**         | APP    | **Tensão** × 100 — byte baixo (Low Byte) da tensão uint16   |
| **17 a 51**    | —      | Reservas preenchidas com zeros `0` (expansão futura)        |

### Arquitetura em Camadas (Separando Código e Ação)

O firmware e o pipeline de software foram separados em camadas independentes, seguindo o conceito do modelo OSI. As funções e rotinas internas se dividem para facilitar manutenções ou reparos, nunca corrompendo uma a outra:

- **Camada PHY (A Física do Rádio):** Centraliza isoladamente a integração com o módulo RFM95, disparando as ordens de transmissão e transferindo fisicamente o array para o ar via onda eletromagnética codificada em LoRa. Trabalha pura, lidando diretamente com impulsos de antena.
- **Camada MAC (Controle de Acesso):** Age controlando o fluxo e ritmo de liberação dos uplinks, garantindo o intervalo entre transmissões (`TX_INTERVAL_MS = 120 s`) e o wear leveling do frame counter no NVS do ESP32.
- **Camada NET (Rede):** Embute no vetor lógico os endereços de Origem e Destino, criando regras de rota que identificam unicamente qual End Device gerou cada pacote.
- **Camada TRANSP (Transporte):** Reagrupa as grandezas medidas e o FCnt preenchendo e formatando o vetor de 52 posições para compatibilidade com o pipeline N2→N6.
- **Camada APP (Aplicação):** Trabalha focada exclusivamente na leitura dos sensores (LDR e tensão), sem envolvimento com os mecanismos de rádio ou rede.

> **Exemplo Simples de Transmissão na Camada Física (PHY):**
>
> ```cpp
> // O único bloco da rotina lidando com o rádio LoRa:
> LMIC_setTxData2(1, payload, sizeof(payload), 0);
> // Porta 1, 4 bytes, uplink não confirmado
> // O LMIC cuida de energizar o RFM95 e propagar o pacote no ar
> ```

---

## 5. Persistência do Frame Counter (NVS Wear Leveling)

Em modo **ABP (Activation By Personalization)**, o End Device não realiza um novo join após reinicializações. Isso exige que o **frame counter (FCnt)** seja salvo persistentemente na memória flash — caso contrário, o servidor de rede (TTN) descartará silenciosamente todos os pacotes com FCnt menor que o último valor registrado, como proteção contra ataques de repetição.

### O Problema do Desgaste da Flash

Salvar o FCnt na flash a cada uplink é destrutivo: memórias flash suportam tipicamente **~10.000 ciclos de escrita por célula**. Com uplinks a cada 2 minutos, isso corresponderia a apenas ~14 dias de operação antes de degradação da memória.

### Solução: Wear Leveling com Slots Rotativos

O firmware implementa uma estratégia de **100 slots rotativos no NVS** do ESP32:

- A cada salvamento, utiliza-se o **próximo slot em ciclo circular** (`fcnt_00` a `fcnt_99`).
- Na leitura após boot, percorre-se todos os slots e retorna o **maior valor encontrado**.
- O FCnt é salvo apenas a cada **10 uplinks** (`FCNT_SAVE_EVERY = 10`), com uma margem de segurança (`+10`) para cobrir possíveis crashes entre salvamentos.

> **Impacto prático:**
>
> - Sem wear leveling: ~100.000 uplinks por vida útil da flash
> - Com wear leveling (100 slots × salva a cada 10): **~10.000.000 uplinks** por vida útil

```cpp
// Salva com margem de segurança a cada FCNT_SAVE_EVERY uplinks
if (fcntSinceSave >= FCNT_SAVE_EVERY) {
    saveFrameCounter(fcntUp + FCNT_SAVE_EVERY);
    fcntSinceSave = 0;
}
```

---

## 6. Pipeline de Software (N2 → N6)

Os dados recebidos pelo servidor TTN são processados por um pipeline Python modular, organizado em níveis numerados:

| Módulo         | Função                                                                                                                                                             |
| -------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| **N2 & N3**    | Conecta via MQTT ao broker TTN, decodifica o JSON de uplink, extrai RSSI/SNR/SF/BW/FCnt e grandezas de aplicação, chama o N4 para persistência                     |
| **N4_storage** | Camada de armazenamento — grava dados brutos em `.jsonl` (`data/raw/`) e resultados processados em `.csv` (`data/processed/`)                                      |
| **N5**         | Camada de abstração estatística — calcula RSSI (média, σ, máx, mín), SNR, PSR (Packet Success Rate via FCnt) e médias de LDR e tensão                              |
| **N6**         | Interface gráfica Tkinter + Matplotlib — 4 subplots em tempo real (RSSI, SNR, PSR, LDR + Tensão), refresh a 800 ms, limiares configuráveis e painel de diagnóstico |

### Cálculo do PSR (Packet Success Rate)

O N5 calcula o PSR analisando as lacunas na sequência de FCnt recebidos. Se o FCnt cresce monotonicamente sem pulos, o PSR é 100%. Cada salto de `N` unidades é contado como `N-1` pacotes perdidos:

```python
recebidos = len(f_cnts_sorted)
esperados = f_cnts_sorted[-1] - f_cnts_sorted[0] + 1
psr = (recebidos / esperados) * 100.0
```

### Interface Gráfica (N6)

A GUI exibe em tempo real, para cada `device_id` detectado:

- **Subplot 1 — RSSI:** Série temporal com linhas de limiar configuráveis (excelente / ruim).
- **Subplot 2 — SNR:** Série temporal com linha de referência em 0 dB.
- **Subplot 3 — PSR acumulado:** Evolução da taxa de sucesso de pacotes.
- **Subplot 4 — LDR e Tensão:** Eixo duplo com luminosidade bruta e tensão da bateria.
