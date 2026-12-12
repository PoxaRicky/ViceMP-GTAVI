# ViceMP v2.0 PRO — Multiplayer Online & LAN para GTA VI (PC)

Framework Multiplayer/Co-op **Cliente + Servidor Autoritativo UDP** para **GTA VI (Xbox Series build `1.0.2.1` via LARP-AMD / ReVIctory + Kerosene / ViceHook)**, com descoberta automática na rede local (estilo Minecraft), conexão por IP direto, blips no mapa, nicks na cabeça e **Painel de Administração completo** — 100% em **Português do Brasil**.

---

## Principais Recursos

- **Servidor Autoritativo UDP (`ViceMP_Server.exe`):** até 16 jogadores simultâneos, baixo consumo de CPU (`< 0,1%`), configuração simples via `server.ini`.
- **Descoberta Automática na LAN (estilo Minecraft):** clique em **Procurar Servidores na Rede (LAN)** dentro do jogo e o plugin encontra e preenche o IP automaticamente.
- **Conexão por IP Direto ou Domínio:** funciona em rede local (`192.168.x.x`), **Radmin VPN**, **Playit.gg** (túnel UDP gratuito) ou **VPS**.
- **HUD Profissional estilo FiveM:** barra superior com status **`ONLINE`**, nome do servidor, jogadores conectados, **Ping real em `ms`**, **ID**, **Cargo (`ADMIN`/`PLAYER`)** e **Saldo `$`**.
- **Nick e Barra de Vida na Cabeça:** exibe **`[ADMIN] Nick`** (dourado) ou **`Nick #ID`** (ciano) + barra de vida acima de todos os jogadores.
- **Blips Reais no Mapa e Minimapa:** veja onde seus amigos estão em qualquer lugar do mapa + atalho **`F6`** para teleportar até eles.
- **Veículos Compartilhados (`NetID`):** sincroniza carros sem duplicar quando dois jogadores entram no mesmo veículo.
- **Painel de Administração (`ADMIN`):**
  - Puxar todos os jogadores até você
  - Curar 100% da vida de todos
  - Dar dinheiro (`+$10.000` / `+$100.000` para todos, ou `+$50.000` para um jogador específico)
  - Enviar **Anúncio Global** com banner dourado no topo da tela de todos
  - Controlar **Horário Global** (`06:00`, `12:00`, `18:00`, `00:00` ou sincronizar o seu)
  - Ligar/Desligar **PvP / Fogo Amigo**
  - Gerenciar jogador individual por ID (Puxar, Curar, Dar Dinheiro, **Kick**)

---

## Como Entrar em um Servidor (Guia para Jogadores / Amigos)

### Pré-requisitos
- **GTA VI** rodando no PC via **LARP-AMD** (recomendado) ou **ReVIctory**.
- **ViceHook.dll** + **Kerosene.asi (`v0.10.1+`)** já instalados na pasta `mods\`.

### Passo a Passo (2 minutos)
1. Baixe o arquivo **`release/ViceMP.asi`** deste repositório.
2. Copie o **`ViceMP.asi`** para a pasta `mods\` do seu emulador (ao lado do `Kerosene.asi` e `ViceHook.dll`):
   - **LARP-AMD:** `...\Larp\mods\ViceMP.asi`
   - **ReVIctory:** `%LOCALAPPDATA%\revictory\mods\ViceMP.asi`
3. Abra o GTA VI normalmente e entre no mapa.
4. Abra o menu Kerosene (**`F5`** no LARP ou **`F7`** no ReVIctory) → **`Addons`** → **`ViceMP Online v2.0`**:
   - Em **`Seu Apelido (Nick)`**, digite seu nome.
   - **Se estiver na mesma rede / Radmin VPN:** clique em **`Procurar Servidores na Rede (LAN)`** (o IP e a porta serão preenchidos automaticamente!).
   - **Se for pela Internet:** digite o endereço em **`IP do Servidor`** e a porta em **`Porta UDP`** (padrão `27777`).
   - Ligue **`Conectar ao Servidor ViceMP`**.
5. Assim que a barra verde **`ONLINE`** aparecer no topo da tela, você está conectado! Aperte **`F6`** para teleportar para o lado dos seus amigos.

---

## Como Criar e Hospedar Seu Próprio Servidor

### 1. Rodar na sua Rede Local (LAN) ou Radmin VPN
1. Baixe a pasta **`release/`** (`ViceMP_Server.exe` e `Iniciar_Servidor.bat`).
2. Abra **`Iniciar_Servidor.bat`**. Na primeira vez, ele cria o arquivo **`server.ini`** automaticamente:
   ```ini
   nome=Servidor ViceMP Brasil
   porta=27777
   max_jogadores=8
   senha_admin=admin123
   pvp_fogo_amigo=0
   hora_inicial=12
   dinheiro_inicial=5000
   ```
3. O console vai mostrar o seu **IP local** (ex.: `192.168.1.19:27777`).
4. **Dica:** O primeiro jogador a entrar (ou quem colocar a `senha_admin` no menu do jogo) recebe automaticamente o cargo **`ADMIN`**!

### 2. Deixar Online na Internet de Graça (Sem Abrir Porta no Roteador)
- **Opção A — Playit.gg (Recomendado, 100% grátis):**
  1. Baixe o agente gratuito em [playit.gg](https://playit.gg) e crie um túnel **UDP** apontando para a porta local **`27777`**.
  2. O Playit gera um endereço público (ex.: `meu-gta6.gl.at.ply.gg:15432`).
  3. Envie esse endereço e porta para seus amigos digitarem no `ViceMP.asi`!
- **Opção B — Radmin VPN:**
  1. Crie uma sala no **Radmin VPN** e convide seus amigos.
  2. Passe seu IP `26.x.x.x` do Radmin (ou peça para clicarem em **Procurar Servidores na Rede (LAN)**).
- **Opção C — VPS 24h Online:**
  1. Suba o `ViceMP_Server.exe` em uma VPS Windows, libere a porta **UDP `27777`** no Firewall e compartilhe o IP da VPS.

---

## Estrutura do Repositório

```text
ViceMP-GTAVI/
├── release/
│   ├── ViceMP_Server.exe      # Servidor UDP pronto para rodar
│   ├── Iniciar_Servidor.bat   # Atalho de inicialização do servidor
│   └── ViceMP.asi             # Plugin cliente pronto para a pasta mods\
└── src/
    ├── vicemp_proto.h         # Protocolo binário UDP v2 (VMP2)
    ├── vicemp_server.cpp      # Código-fonte C++17 do servidor autoritativo
    ├── vicemp_client.cpp      # Código-fonte C++17 do plugin Kerosene/ViceHook
    ├── coop_engine.h          # Helpers GTA VI 1.0.2.1 (spawner TLS, projeção 3D)
    └── build.bat              # Script de compilação MSVC x64 (Visual Studio 2022)
```

---

## Como Compilar do Zero
Requer **Visual Studio 2022 Build Tools (C++ x64)** e o **Kerosene / ViceHook SDK**:
```bat
cd src
build.bat
```

> Projeto educacional e comunitário para modo cooperativo offline/LAN em **GTA VI build 1.0.2.1**.
