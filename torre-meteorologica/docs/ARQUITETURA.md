# Arquitetura

## Fluxo

1. O ESP32 conta pulsos do anemômetro e do pluviômetro (interrupções) e lê o sensor DHT.
2. A cada `INTERVALO_MEDICAO` converte pulsos em km/h e mm, monta o JSON e faz `POST /dados` por HTTPS, com o token da estação no header `Authorization: Bearer`.
3. A API valida `ts`, calcula o SHA-256 do token, procura em `estacoes (token_hash, ativa = TRUE)` e grava em `leituras`.
4. `ON CONFLICT (estacao_id, coletado_em) DO NOTHING` descarta duplicata exata do mesmo instante.

## Decisões registradas

- **HTTP POST em vez de UDP.** A versão anterior enviava UDP. O ESP32 sai por hotspot 4G de um celular Android sem root, que não permite o roteamento de sub-rede do Tailscale; por isso o ESP32 fica fora da tailnet e fala com uma URL pública HTTPS (Tailscale Funnel). O endpoint é, portanto, **público**: a autenticação por token é a única barreira.
- **Token no header, não no corpo.** `Authorization: Bearer <token>`.
- **Banco guarda hash do token.** Vazamento do banco não revela os tokens.
- **Timestamp vem do dispositivo (NTP).** O servidor rejeita `ts < 1700000000` para barrar relógio não sincronizado. `configTime(0, 0, ...)`: o ESP32 trabalha em UTC.
- **Chuva por janela.** O contador do pluviômetro é zerado a cada janela; o consumidor soma as janelas para obter acumulados.

## Componentes

| Componente | Tecnologia |
|---|---|
| Firmware | ESP32, Arduino framework, ArduinoJson 7, PlatformIO |
| API | Python, FastAPI, uvicorn, psycopg2 (pool de 1–20 conexões) |
| Banco | PostgreSQL (`db_meteorologia`) |
| Exposição | Tailscale Funnel (HTTPS, certificado Let's Encrypt do domínio `.ts.net`) |
| Processo | systemd (`servidor.service`) |

## Hardware (pinos no código atual)

| Função | GPIO | Observação |
|---|---|---|
| Anemômetro | 4 | `INPUT_PULLUP`, interrupção `FALLING`; raio 0,147 m |
| Pluviômetro | 3 | `INPUT_PULLUP`, interrupção `FALLING`, debounce 200 ms; 0,25 mm/pulso |
| DHT | 2 | biblioteca `Bonezegei_DHT11` (ver problemas conhecidos, item 3) |
| LED | 13 | alterna a cada pulso do anemômetro |

Validade desses pinos depende da placa exata — ver problemas conhecidos, item 12.
