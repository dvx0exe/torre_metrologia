# Torre Meteorológica de Baixo Custo

Estação meteorológica com ESP32 que mede vento e chuva (por interrupção de pulsos) e temperatura e umidade (sensor DHT), e envia as leituras por HTTPS para uma API FastAPI que grava em PostgreSQL.

> **Status: protótipo.** Validado de ponta a ponta apenas na API, com `curl` (envio válido → 200; `ts` inválido → 400).
> **Não confirmado:** o firmware atual rodando contra o servidor, a calibração dos sensores e a precisão das medições.
> Não use os dados para nenhuma decisão antes de ler a seção [Antes de confiar nos dados](#antes-de-confiar-nos-dados).

## Antes de confiar nos dados

Os pontos abaixo afetam diretamente o que chega ao banco. A lista completa (14 itens, com correções propostas) está em [`docs/PROBLEMAS_CONHECIDOS.md`](docs/PROBLEMAS_CONHECIDOS.md).

| Problema | Efeito |
|---|---|
| O código usa a biblioteca `Bonezegei_DHT11`. Se o sensor físico for DHT22/AM2302 (o AM2302 é um DHT22), o formato dos dados é outro | Valores errados, porém plausíveis, que passam em qualquer validação da API |
| `radiacao_wm2` é enviado como `0.0` fixo (não há sensor lido) | O banco registra "0 W/m²" como medição, inclusive ao meio-dia |
| Envio a cada 5 s, com handshake TLS novo a cada POST | 17.280 requisições/dia por estação; consumo de dados do hotspot 4G e de energia |
| Sem buffer nem retry | Falha de rede ou servidor fora = leitura perdida |
| Se o Wi-Fi não estiver disponível no boot, o NTP nunca sincroniza | O dispositivo para de enviar até ser reiniciado |
| O pool de conexões do banco é criado uma única vez, na importação | Se o PostgreSQL estiver fora nesse instante, a API fica sem banco até reiniciar o processo |
| Velocidade do vento sem calibração e sem debounce no anemômetro | A velocidade é uma estimativa até ser comparada com uma referência |
| `banco/schema.sql` foi reconstruído a partir do código | Pode diferir do banco real em tipos, índices e constraints |

## Arquitetura

```
ESP32 (anemômetro, pluviômetro, DHT)
   │  HTTPS POST /dados  (Authorization: Bearer <token>)
   ▼
URL pública HTTPS (Tailscale Funnel)  ──►  FastAPI/uvicorn (127.0.0.1:8080)
                                                 │
                                                 ▼
                                          PostgreSQL (db_meteorologia)
                                          tabelas: estacoes, leituras
```

O endpoint é **público**: o ESP32 sai por hotspot 4G de um celular Android sem root, que não permite o roteamento de sub-rede do Tailscale, então ele fica fora da tailnet. A autenticação por token é a única barreira.

Decisões e justificativas: [`docs/ARQUITETURA.md`](docs/ARQUITETURA.md).

## Estrutura

| Pasta | Conteúdo |
|---|---|
| `firmware/` | Projeto PlatformIO do ESP32 (`src/main.cpp`, `include/*.example`) |
| `servidor/` | API (`api_meteorologia.py`), `requirements.txt`, `.env.example`, unit systemd |
| `banco/` | `schema.sql` (**reconstruído do código, conferir com o banco real**) |
| `scripts/` | `gerar_token.sh` (token + SQL de cadastro), `testar_envio.sh` (teste externo da API) |
| `docs/` | Arquitetura, problemas conhecidos, checklist de migração de servidor |

## Hardware

Pinos definidos em `firmware/src/main.cpp`:

| Função | GPIO | Observação |
|---|---|---|
| Anemômetro | 4 | `INPUT_PULLUP`, interrupção `FALLING`; raio 0,147 m; 1 pulso por volta |
| Pluviômetro | 3 | `INPUT_PULLUP`, interrupção `FALLING`, debounce 200 ms; 0,25 mm/pulso |
| DHT | 2 | biblioteca `Bonezegei_DHT11` |
| LED | 13 | alterna a cada pulso do anemômetro |

Essas constantes (raio, mm por pulso) são valores do código, não resultados de calibração.

A placa exata não está registrada: `platformio.ini` usa `esp32dev` como placeholder. Em ESP32 clássico, o GPIO3 é o RX da UART0 (usada pelo `Serial`) e o GPIO2 é pino de boot. Em placas com USB nativo, o `while (!Serial)` do `setup()` trava o firmware quando não há computador conectado. Confira o datasheet da sua placa antes de ligar os sensores (item 12 de `PROBLEMAS_CONHECIDOS.md`).

## Contrato da API

`POST /dados`, header `Authorization: Bearer <token da estação>`, corpo JSON:

| Campo | Tipo | Obrigatório | Observação |
|---|---|---|---|
| `ts` | int | sim | epoch UTC em segundos; `< 1700000000` é rejeitado (400) |
| `janela_s` | int | sim | duração da janela de medição |
| `radiacao_wm2` | float | sim | **não aceita `null`** (422); hoje o firmware envia `0.0` fixo |
| `chuva_mm` | float | sim | chuva acumulada **na janela** |
| `vento_kmh` | float | sim | |
| `temperatura_c` | float | não | `null` se o sensor falhar |
| `umidade_pct` | float | não | `null` se o sensor falhar |
| `rajada_kmh` | float | não | aceito, **mas não gravado** |

Respostas:

| Código | Quando |
|---|---|
| `200` | Gravado, ou pacote duplicado para o mesmo `ts` (a API não distingue os dois casos no status) |
| `400` | `ts` inválido |
| `401` | Token inválido ou estação inativa. Sem o header `Authorization`, a API recente do FastAPI também responde `401`; versões mais antigas respondem `403`, e o `requirements.txt` não fixa versões |
| `422` | Corpo fora do formato |
| `500` | Erro interno ou banco indisponível |

Ordem das verificações: header presente → formato do corpo → `ts` → disponibilidade do banco → token. Na prática, um `ts` inválido recebe `400` e, com o banco fora, qualquer token recebe `500`, em ambos os casos antes de o token ser conferido.

`GET /saude` retorna `{"status": "ok", "banco": "conectado" | "falha"}`. O campo `status` é **sempre** `"ok"`, mesmo com o banco fora; quem monitora deve olhar `banco`.

## Como rodar

### Requisitos

Python 3, PostgreSQL, [PlatformIO](https://platformio.org/) e um ESP32. Para expor a API na internet, Tailscale com Funnel habilitado, ou um VPS com proxy reverso (Caddy ou nginx) e TLS. Todos os comandos abaixo partem da **raiz do repositório**.

### 1. Banco

```bash
sudo -u postgres createuser --pwprompt <usuario>
sudo -u postgres createdb -O <usuario> db_meteorologia
psql -h localhost -U <usuario> -d db_meteorologia -f banco/schema.sql
```

Use `-h localhost`: pelo socket Unix o PostgreSQL usa autenticação *peer* e a conexão com senha falha.

### 2. Token da estação

```bash
./scripts/gerar_token.sh
```

O script imprime o token (texto plano) e dois comandos SQL: `INSERT` para estação nova, `UPDATE ... WHERE id = 1` para rotação de token. Rode o que se aplica no banco:

```bash
psql -h localhost -U <usuario> -d db_meteorologia -c "<SQL impresso>"
```

O banco guarda só o SHA-256 do token. O texto plano vai apenas para o `secrets.h` do ESP32.

### 3. Servidor

```bash
cd servidor
python3 -m venv venv && source venv/bin/activate
pip install -r requirements.txt
cp .env.example .env && chmod 600 .env   # preencher DB_USER e DB_PASSWORD
uvicorn api_meteorologia:app --host 127.0.0.1 --port 8080
```

A variável é `DB_PASSWORD` (não `DB_PASS`). A API cria `servidor_meteorologia.log` no diretório de execução (rotativo, 5 MB, 3 backups).

**Como serviço (systemd):** `servidor/deploy/servidor.service` assume o projeto em `/home/SEU_USUARIO/servidor_meteorologia`, com `venv/` dentro dele. Num clone deste repositório o código está em `<clone>/servidor`, então **ajuste `WorkingDirectory` e `ExecStart`** além de substituir `SEU_USUARIO`. Depois: `sudo systemctl enable --now servidor.service`.

**Exposição pública:** com Tailscale, habilite MagicDNS e HTTPS no tailnet, permita Funnel para o nó e rode `sudo tailscale funnel --bg 8080` (confirme a sintaxe com `tailscale funnel --help` na versão instalada). Passo a passo e alternativa com VPS: [`docs/MIGRACAO_SERVIDOR.md`](docs/MIGRACAO_SERVIDOR.md).

### 4. Firmware

```bash
cd firmware/include
cp secrets.h.example secrets.h   # Wi-Fi, token, URL do servidor
cp ca_cert.h.example ca_cert.h   # certificado raiz que assina o domínio do servidor
```

Antes de compilar, ajuste `firmware/platformio.ini`:

- `board`: o modelo exato da sua placa (hoje `esp32dev`, placeholder).
- `lib_deps`: **adicione a biblioteca do DHT**. O arquivo só lista o ArduinoJson, então `pio run` falha em `#include <Bonezegei_DHT11.h>` até isso ser feito. Confirme o nome da biblioteca no registro do PlatformIO e, se o sensor for DHT22/AM2302, troque a biblioteca e o código de leitura em `main.cpp` (ver tabela de problemas acima).

```bash
cd firmware && pio run -t upload
```

O certificado em `ca_cert.h` deve ser o da CA que assina o domínio do servidor. No setup original era a ISRG Root X1 (Let's Encrypt), usada pelo domínio `.ts.net` do Funnel. Se o domínio ou a CA mudar, troque o certificado.

### 5. Teste externo

```bash
BASE_URL=https://<host> TOKEN=<token> ./scripts/testar_envio.sh
```

Esperado: `/saude` com banco conectado, POST válido → `200`, `ts` inválido → `400`, token inválido → `401`.

## Segredos

Nunca versionados (ver `.gitignore`): `servidor/.env`, `firmware/include/secrets.h`, dumps `*.sql` (exceto `banco/schema.sql`), `.bash_history`.

Os tokens de estação e a senha do banco do ambiente antigo passaram por chat e log: trate-os como expostos e gere novos antes de usar o repositório em produção.

## Documentação

- [`docs/ARQUITETURA.md`](docs/ARQUITETURA.md): fluxo, decisões registradas, componentes e pinos
- [`docs/PROBLEMAS_CONHECIDOS.md`](docs/PROBLEMAS_CONHECIDOS.md): revisão do código com prioridades e correções
- [`docs/MIGRACAO_SERVIDOR.md`](docs/MIGRACAO_SERVIDOR.md): checklist para trocar de servidor

## Licença

Ainda não definida. Sem arquivo de licença, o código fica com todos os direitos reservados; defina antes de tornar o repositório público.
