# ViceMP v4.0 STANDALONE PRO — Servidor Multiplayer Online & RP para GTA VI (`1.0.2.1`)

> **100% Independente do Kerosene (Anti-Cheat / Sem Menu de Spawner para Jogadores)!**  
> Jogue GTA VI Online, Co-op ou RP com seus amigos (LAN, Radmin VPN ou Internet), com **Menu In-Game Próprio (`F9`)**, **Chat RP por Tecla (`T` digita / `L` histórico completo)**, **Painel Web txAdmin (`http://localhost:8080`)**, **Banner de Boas-Vindas Cinematográfico**, **Spawn Oficial sincronizado** e **Contas Persistentes**.

---

## Novidades da Versão `v4.0 STANDALONE PRO`

- **100% Standalone (NÃO precisa de Kerosene!):** seus jogadores só colocam **`ViceMP.asi`** na pasta `mods/` (sobre o `ViceHook` padrão do LARP/ReVIctory). Assim eles **não** entram no seu servidor com menu de cheats/spawner de carros!
- **Menu In-Game Próprio (`F9`) com Visual Glassmorphism + Vice Neon:**
  - Cartão grande e inconfundível de status: **`● CONECTADO`** (verde), **`● CONECTANDO...`** (âmbar) ou **`● DESCONECTADO`** (vermelho).
  - 4 abas limpas (**`CONEXÃO`**, **`JOGADORES`**, **`ADMIN`**, **`VISUAL`**) com edição inline de Nick, IP, Senha Admin e Anúncios, salvando tudo em `ViceMP_Client.ini`.
- **Chat RP Profissional por Teclas (`T` + `L`):**
  - **`T`**: abre a digitação direta no chat (bloqueia o movimento do personagem enquanto você digita!). Suporta comandos de barra: `/ajuda`, `/spawn`, `/tp <id>`, `/limpar` e (para Admin) `/curar`, `/reparar`, `/anuncio <texto>`.
  - **`L`**: abre/fecha o **Histórico Completo do Chat** (últimas 14 mensagens com horário `[HH:MM]`, incluindo `[SERVIDOR] Fulano entrou / saiu`, mesmo depois que sumiram da tela!).
  - No modo normal, as mensagens aparecem limpas por 10 segundos e somem com fade-out suave.
- **Nameplates (Nicks) Limpos & Translúcidos:**
  - **Auto-Hide no Veículo**: seu próprio nick desaparece automaticamente quando você entra em um carro para nunca atrapalhar a visão!
  - Nos jogadores remotos: pílula quase transparente com fade progressivo por distância, acento fino por cargo (`[ADMIN]` dourado, `[VIP]` roxo neon, `Player #ID` ciano) e barra de vida minimalista.
- **Banner Cinematográfico de Boas-Vindas:** animação suave de fade-in/fade-out em Glassmorphism + faixa dupla Vice Pink & Cyan exibindo `"SEJA BEM-VINDO AO SERVIDOR [NOME]"`, modo, cargo e teclas rápidas.
- **Painel Web Local txAdmin (`http://localhost:8080`):** controle jogadores, dinheiro, cargos, horário, PvP, anúncios, **envie mensagens direto no Chat RP como `[SERVIDOR]`**, edite o nome/boas-vindas e gerencie a pasta `plugins/`.

---

## Atalhos no Jogo

| Tecla | Função |
| :--- | :--- |
| **`F9`** | Abre / Fecha o **Painel ViceMP** (Conexão, Jogadores, Admin, Visual) |
| **`T`** | Abre o **Chat RP** para digitar (`ENTER` envia, `ESC` cancela) |
| **`L`** | Abre / Fecha o **Histórico Completo do Chat** (mensagens antigas + entradas/saídas) |
| **`F6`** | Teleporte rápido até o 1º amigo online |

---

## Como Entrar em um Servidor (Tutorial para Jogadores)

1. Baixe apenas o arquivo [`release/ViceMP.asi`](release/ViceMP.asi) (não precisa instalar Kerosene!).
2. Copie `ViceMP.asi` para a pasta `mods` do seu GTA VI:
   - **LARP-AMD:** `...\larp-amd\Larp\mods\ViceMP.asi`
   - **ReVIctory:** `...\revictory\mods\ViceMP.asi`
3. Abra o GTA VI e aperte **`F9`** para abrir o **Painel ViceMP**.
4. Configure seu **Apelido (Nick)**, clique em **`Procurar Servidores LAN`** (mesma rede) ou digite o **IP do Servidor** (Radmin VPN / Playit.gg) e aperte `ENTER` em **`Conectar ao Servidor`**.

---

## Como Criar e Hospedar Seu Próprio Servidor

1. Baixe a pasta [`release/`](release/) (`ViceMP_Server.exe`, `Iniciar_Servidor.bat`, `Abrir_Painel_Web.bat`, `web/index.html`, `plugins/`).
2. Execute **`Iniciar_Servidor.bat`** — o servidor inicia na porta UDP **`27777`** e abre o **Painel Web Admin** em **`http://localhost:8080`**.
3. Para amigos conectarem pela internet, use **Radmin VPN** (IP `26.x.x.x`) ou **Playit.gg** (túnel UDP na porta `27777`).

---

## Créditos
Criado por **PoxaRicky** para GTA VI (`1.0.2.1`) sobre **ViceHook**.
