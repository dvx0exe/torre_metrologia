# Checklist de migração de servidor

## Antes de desligar o servidor antigo

- [ ] `pg_dump -U <usuario> -d db_meteorologia --schema-only --no-owner -f schema_real.sql`; comparar com `banco/schema.sql` e substituí-lo pelo conteúdo real.
- [ ] `pip freeze` no interpretador que o systemd usa; atualizar `servidor/requirements.txt` com as versões reais.
- [ ] Decidir se algum dado de `leituras` vale migrar (no último conferido havia 2 linhas de teste).
- [ ] **Não** levar: `.bash_history`, `.env` antigo, `backup_antes_migracao.sql`, `servidor.py` e `servidor_meteorologia.py` (versões UDP), `venv/`.

## Credenciais a renovar

Passaram por chat e log e devem ser tratadas como expostas: os dois tokens de estação e a senha do usuário do banco. Se o link do chat de origem estiver compartilhado, o conteúdo dele está acessível a quem tiver o link.

## Servidor novo

- [ ] Sistema atualizado, usuário não-root, firewall ligado. Conferir o tamanho do volume raiz após a instalação (no servidor antigo, a raiz tinha 9,75 GB num disco virtual de 20 GB: a instalação padrão com LVM não ocupa o disco inteiro).
- [ ] PostgreSQL: criar usuário e banco, aplicar o schema. Conectar com `-h localhost` para usar senha (pelo socket Unix o PostgreSQL usa autenticação *peer*, que falhou antes com "Peer authentication failed").
  ```bash
  sudo -u postgres createuser --pwprompt <usuario>
  sudo -u postgres createdb -O <usuario> db_meteorologia
  psql -h localhost -U <usuario> -d db_meteorologia -f banco/schema.sql
  ```
- [ ] Código: clonar o repositório; `python3 -m venv venv`; `pip install -r requirements.txt`; criar `servidor/.env` (`chmod 600`) a partir de `.env.example`. A variável é `DB_PASSWORD` (a versão antiga do `.env` usava `DB_PASS`, e foi isso que quebrou a conexão em 01/10).
- [ ] systemd: copiar `servidor/deploy/servidor.service`, substituir `SEU_USUARIO`, `sudo systemctl enable --now servidor.service`.
- [ ] Exposição pública, uma das duas:
  - **Tailscale Funnel:** habilitar MagicDNS e HTTPS no tailnet, permitir Funnel para o nó, `sudo tailscale funnel --bg 8080` (confirmar a sintaxe com `tailscale funnel --help` na versão instalada) e `tailscale funnel status`.
  - **VPS com IP público:** proxy reverso (Caddy ou nginx) com TLS e domínio próprio, encaminhando para `127.0.0.1:8080`.
  Em ambos os casos o hostname muda: atualizar `SECRET_SERVER_URL` e, se a autoridade certificadora mudar, `ROOT_CA` no firmware.
- [ ] Token novo: `./scripts/gerar_token.sh`; rodar o SQL impresso no servidor; colocar o token em `SECRET_TOKEN` no `secrets.h`; regravar o ESP32.
- [ ] Testar: `BASE_URL=https://<host> TOKEN=<token> ./scripts/testar_envio.sh` (esperado: 200, 400, 401).
- [ ] Só desligar o servidor antigo depois que o ESP32 estiver gravando no novo.
