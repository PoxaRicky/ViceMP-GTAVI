# ViceMP v3.0 PRO — Servidor Multiplayer Online & RP para GTA VI (`1.0.2.1`)

> **Jogue GTA VI em modo Online, Co-op ou RP com seus amigos (LAN, Radmin VPN ou Internet), com Painel Web estilo txAdmin (`http://localhost:8080`), Banner de Boas-Vindas, Spawn Oficial sincronizado, Contas Persistentes, Chat RP Global e Painel de Administração completo!**

---

## Novidades da Versão `v3.0 PRO` (20+ Melhorias)

1. **Painel Web Local estilo txAdmin (`http://localhost:8080`)**: embutido direto no `ViceMP_Server.exe` — gerencie jogadores, dinheiro, cargos, horário, PvP, anúncios, nome do servidor e plugins direto pelo navegador (Chrome/Edge), mesmo fora do jogo!
2. **Banner de Boas-Vindas ao Entrar**: exibe `"SEJA BEM-VINDO AO SERVIDOR [NOME]"` + mensagem personalizada + modo de jogo (`RP + Historia`) e seu cargo ao conectar.
3. **Sincronização de Spawn Oficial**: o Admin pode definir qualquer lugar do mapa como **Spawn Oficial**; novos jogadores que entrarem de outro ponto do mapa/save são levados automaticamente para o ponto oficial do servidor!
4. **Detector de Região de Leonida em Tempo Real**: identifica automaticamente em qual região cada jogador está (`Vice City`, `Vice Beach`, `Leonida Keys`, `Port Gellhorn`, `Grassrivers`, `Ambrosia`, `Mount Kalaga`) e exibe na barra superior, na lista in-game e no Painel Web.
5. **Contas Persistentes (`accounts.ini`)**: salva automaticamente o saldo (`$`) e o cargo (`PLAYER`, `VIP`, `ADMIN`) de cada jogador pelo nick!
6. **Sistema de Cargos Coloridos**: `[ADMIN]` (dourado), `[VIP]` (roxo neon) e `Player #ID` (ciano) acima da cabeça + barra de vida + indicador `[Carro]` / `[X]`.
7. **Chat RP Global**: envie mensagens pelo menu e acompanhe o feed de chat + entradas/saídas no canto inferior esquerdo da tela.
8. **Salário Automático RP (Paycheck)**: credita automaticamente bônus em dinheiro a cada 5 minutos (configurável em `server.ini`).
9. **Reparo Global de Veículos**: o Admin pode consertar instantaneamente os carros de todos os jogadores (no jogo ou pelo Painel Web).
10. **Sistema de Banimento por IP (`bans.txt`)**: expulse (Kick) ou bana permanentemente por IP diretamente pelo Painel Web ou Menu Admin.
11. **Edição ao Vivo do Servidor**: mude o Nome do Servidor, Mensagem de Boas-Vindas, Modo, Máx. de Jogadores, Paycheck, Senha Admin e Spawn Oficial pelo Painel Web com sincronização instantânea!
12. **Gerenciador de Pasta `plugins/`**: visualize todos os plugins/mods instalados na pasta `plugins/` do servidor direto pelo Painel Web.
13. **Lista de Jogadores Online no Jogo**: submenu exclusivo mostrando todos os slots conectados, cargo, região e distância em metros, com teleporte direto para qualquer ID.
14. **Auto-Reconexão Inteligente**: se o servidor cair ou reiniciar, o cliente reconecta automaticamente sem precisar fechar o jogo.
15. **Descoberta Automática LAN (estilo Minecraft)**: 1 clique em `Procurar Servidores na Rede (LAN)` preenche IP e Porta automaticamente.
16. **Blips Reais no Mapa & Radar**: localização em tempo real de todos os jogadores no minimapa e mapa grande.
17. **Veículos Sincronizados sem Duplicar**: NetID único + suporte a carona no mesmo carro.
18. **Armas & Tiros Sincronizados**: com alternância de PvP / Fogo Amigo pelo Admin.
19. **Horário Global Sincronizado**: presets de Amanhecer (06h), Meio-Dia (12h), Pôr do Sol (18h) e Meia-Noite (00h).
20. **Modo História + RP Liberado**: funciona em cima do seu save do GTA VI (`LARP-AMD` ou `ReVIctory`) sem perder progresso!

---

## Como Entrar em um Servidor (Tutorial para Jogadores)

### 1. Requisitos
- GTA VI PC (`1.0.2.1`) rodando em **LARP-AMD** (recomendado) ou **ReVIctory**.
- **Kerosene** (mod menu base) já instalado na pasta `mods/`.

### 2. Instalação do Plugin Cliente (`ViceMP.asi`)
1. Baixe o arquivo [`release/ViceMP.asi`](release/ViceMP.asi) deste repositório.
2. Copie `ViceMP.asi` para a pasta `mods` do seu jogo:
   - **LARP-AMD:** `...\larp-amd\Larp\mods\ViceMP.asi`
   - **ReVIctory:** `...\revictory\mods\ViceMP.asi`
3. Inicie o GTA VI normalmente.

### 3. Conectando ao Servidor
1. Dentro do jogo, abra o menu do Kerosene (**`F5`** no LARP-AMD ou **`F7`** no ReVIctory).
2. Vá em **`Addons` → `ViceMP Online v3.0 PRO`**.
3. Preencha seu **Apelido (Nick)**.
4. Escolha como conectar:
   - **Mesma rede Wi-Fi/Cabo (LAN):** clique em **`Procurar Servidores na Rede (LAN)`** — o IP e a porta serão preenchidos sozinhos!
   - **Internet (Radmin VPN / Playit.gg / IP Direto):** digite o IP fornecido pelo dono do servidor em **`IP do Servidor`** e a porta (padrão `27777`).
5. Ative **`Conectar ao Servidor ViceMP`**.
6. Pronto! O banner `"SEJA BEM-VINDO AO SERVIDOR"` aparecerá no topo da tela. Aperte **`F6`** a qualquer momento para teleportar até um amigo!

---

## Como Criar e Hospedar Seu Próprio Servidor (Tutorial para Host)

### 1. Baixar os Arquivos do Servidor
Baixe toda a pasta [`release/`](release/) mantendo esta estrutura:
```text
ViceMP/
├── ViceMP_Server.exe
├── Iniciar_Servidor.bat
├── Abrir_Painel_Web.bat
├── web/
│   └── index.html
└── plugins/
    └── LEIA-ME.txt
```

### 2. Iniciar o Servidor + Painel Web
1. Execute **`Iniciar_Servidor.bat`**.
2. O servidor abrirá no console e seu navegador abrirá automaticamente o **Painel Web Admin** em **`http://localhost:8080`**.
3. No Painel Web você pode mudar o nome do servidor, mensagem de boas-vindas, modo, senha de Admin, dar dinheiro, curar, expulsar/banir e enviar anúncios na tela de todos!

### 3. Como Seus Amigos Conectam pela Internet?
- **Opção A (Mais Fácil — Radmin VPN):** Instale o [Radmin VPN](https://www.radmin-vpn.com/) (grátis), crie uma sala e passe o IP `26.x.x.x` para seus amigos.
- **Opção B (Sem VPN — Playit.gg):** Crie um túnel **UDP** na porta **`27777`** no [Playit.gg](https://playit.gg/) e passe o endereço gerado (`exemplo.gl.at.ply.gg:xxxxx`).
- **Opção C (Mesma Rede Local):** Basta iniciar o servidor; seus amigos clicam em `Procurar Servidores na Rede (LAN)` dentro do jogo.

---

## Compilando do Código-Fonte

Todo o código C++ está em [`src/`](src/):
- `vicemp_proto.h` — Protocolo binário UDP `VMP3`
- `vicemp_server.cpp` — Servidor UDP + Servidor Web HTTP embutido (`:8080`)
- `vicemp_client.cpp` — Plugin Cliente Kerosene (`ViceMP.asi`)
- `build.bat` — Script de compilação MSVC x64

---

## Créditos
Criado por **PoxaRicky** com base no SDK **Kerosene** para GTA VI (`1.0.2.1`).
