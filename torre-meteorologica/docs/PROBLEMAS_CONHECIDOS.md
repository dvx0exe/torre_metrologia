# Problemas conhecidos

Revisão do código **como estava quando foi validado** (POST válido → 200; `ts` inválido → 400). O primeiro commit reproduz esse estado de propósito, para que o histórico mostre o que foi testado; as correções entram em commits seguintes. Itens marcados *(condicional)* dependem de algo que o material de origem não permite confirmar.

## Alta prioridade

**1. O schema do banco não estava versionado.**
`banco/schema.sql` foi reconstruído a partir do `INSERT`/`SELECT` e da saída do `psql`: só tem as colunas que o código comprova. Constraints, índices e tipos reais podem diferir. Rodar `pg_dump --schema-only --no-owner` no servidor antigo **antes de desligá-lo** e substituir o arquivo.

**2. `radiacao_wm2` é enviado como 0.0 fixo.**
O firmware não lê nenhum sensor de radiação e escreve `doc["radiacao_wm2"] = 0.0`; a API exige `float` não nulo. O banco passa a registrar "0 W/m²" como medição, inclusive ao meio-dia. Correção: `Optional[float] = None` na API (a coluna já é nula-permitida no `schema.sql`) e o firmware enviar `null` até existir leitura real.

**3. Biblioteca de DHT11 no código. *(condicional)***
O código usa `Bonezegei_DHT11` e imprime "DHT11". Se o sensor físico for DHT22/AM2302, o formato dos dados é diferente (16 bits por grandeza, com casa decimal) e uma biblioteca de DHT11 devolve valores errados porém plausíveis, que passam em qualquer validação da API. Conferir o rótulo do sensor. Se for DHT11, a especificação do fabricante (datasheet) é ±2 °C e ±5 % UR: comparar com a estação automática do INMET mais próxima antes de usar os dados.

**4. Envio a cada 5 s, com handshake TLS novo a cada POST.**
`INTERVALO_MEDICAO = 5000` e `janela_s = 5`; o teste manual e o plano usam janela de 60 s. São 17.280 POSTs/dia (86.400 / 5), cada um com um `WiFiClientSecure` novo e handshake completo: consumo de dados do hotspot 4G (ordem de grandeza de dezenas de MB/dia só em handshake — estimativa, não medida), energia e ~6,3 milhões de linhas/ano por estação (contra ~526 mil com 60 s). Correção: acumular janelas e enviar a cada 60 s.

**5. Sem buffer nem retry.**
Falha no POST (servidor fora, sem sinal) = leitura perdida para sempre. O servidor ficava numa VM em notebook, então desligar o notebook gera buracos. A idempotência do `ON CONFLICT` só protegeria um reenvio que mantivesse o `ts` original; o firmware não reenvia.

**6. Wi-Fi fora no boot = nunca sincroniza NTP.**
`configTime` só é chamado dentro do `if (WiFi.status() == WL_CONNECTED)` do `setup()`, após no máximo 10 s de tentativas (20 × 500 ms). Se o hotspot subir depois do ESP32 (queda de energia na torre, por exemplo), o dispositivo fica sem hora e `enviarDadosHTTPServer` retorna em silêncio até reiniciar. Correção: tentar `configTime` e reconectar no `loop()`.

**7. O pool do banco nunca se recupera.**
`ThreadedConnectionPool` é criado uma vez, na importação. Se o PostgreSQL não aceitar a conexão naquele instante (aconteceu em 01/10: `no password supplied`), `db_pool` fica `None` até o processo reiniciar. `Restart=always` não ajuda porque o processo não morre; `/saude` reporta `"falha"` e nada mais acontece. Correção: criar o pool sob demanda, com retry.

## Média prioridade

**8. Cálculo de vento.**
`rpm` divide os pulsos sempre por 5 s, mas o `POST` bloqueia o `loop()` (timeouts de 8 s): se demorar, a janela real fica maior que 5 s e a velocidade sai superestimada (chuva não é afetada: usa contagem absoluta). Usar o tempo real decorrido. Além disso: assume 1 pulso por volta, não aplica fator de calibração de anemômetro de conchas e não tem debounce no anemômetro (o pluviômetro tem; se for reed switch, ricochetes são contados). Sem comparação com uma referência, a velocidade é estimativa.

**9. `rajada_kmh` é aceito e descartado.** O modelo recebe o campo; o `INSERT` não o grava.

**10. `codigo = 200/201` nunca é usado.** A API sempre responde 200, mesmo para registro novo.

**11. Endpoint público sem limite de taxa.**
Qualquer requisição com `ts` válido e qualquer valor em `Authorization` abre uma conexão do pool (máx. 20) e faz uma consulta; é possível esgotar o pool sem token válido. `/saude` é público e revela o estado do banco. Mitigações: rate limit no proxy, checar formato do token (64 hex) antes de consultar o banco, cache do hash em memória.

**12. Placa e pinos. *(condicional)***
A placa exata não está registrada no repositório (`platformio.ini` usa `esp32dev` como placeholder). Em ESP32 clássico, GPIO3 é o RX da UART0 usada pelo `Serial` (conflito com o pluviômetro) e GPIO2 é pino de boot (strapping). Em placas com USB nativo, `while (!Serial) { yield(); }` no `setup()` trava indefinidamente quando não há computador conectado, o que impede o firmware de iniciar alimentado em campo. Conferir no datasheet da placa.

**13. Sem política de retenção.** Há requisito de manter todo o histórico; planejar particionamento por tempo ou tabela de agregados (hora/dia) antes de o volume crescer.

**14. Unit systemd antigo.** Usava `/usr/bin/python3` fora do venv, `--host 0.0.0.0` e `Description` de "Servidor UDP". Corrigido em `servidor/deploy/servidor.service`.
