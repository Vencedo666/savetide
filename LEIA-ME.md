# SaveTide 0.9.1 (protótipo)

Leva saves de emulador entre PC e Nintendo Switch, com histórico de versões. Por Vencedo.

## Instalar

Os arquivos estão em https://github.com/Vencedo666/savetide/releases/latest.

**PC:** abra o `SaveTide.exe`. Não precisa instalar. O Windows pode avisar "editor desconhecido", porque o programa não é assinado.

**Switch (Atmosphère):** copie o arquivo para `SD:/switch/savetide/savetide.nro`.

## Primeira vez

1. **PC:** abra o SaveTide, clique em "Entrar com o Google" e confirme. Depois, "Procurar no PC" acha o PPSSPP.
2. **Switch:** abra o SaveTide, aperte A e confirme o código pelo celular em `google.com/device`.

**Pastas:** no seletor dá para navegar ou colar o endereço (com ou sem aspas) e apertar Enter. No PPSSPP, pode apontar a pasta do próprio emulador: ele acha a `SAVEDATA` dentro dela. "Procurar no PC" também olha dentro de subpastas de `Emuladores`, inclusive as que começam com ponto.

Isso vale quando o arquivo `google.json` acompanha o programa (veja abaixo). Os dois dispositivos falam direto com o Drive; nenhum depende do outro.

## Jogos do próprio Switch (como um cloud save)

Além de emuladores, o SaveTide guarda os saves dos jogos do console, com histórico, como o cloud save da PS Plus.

1. **Ativar:** Ajustes, Emuladores, **Jogos do Switch**. Escolha o usuário do console.
2. **Usar:** igual aos emuladores. **X** envia o que mudou e baixa o que veio de outro Switch. **Y** mostra as versões e volta no tempo.
3. **Outro Switch:** ative lá com o usuário que vai continuar. Abra o jogo uma vez antes, para ele criar o save; depois baixe pelo SaveTide.

Cuidados:
- **Feche o jogo** (botão Home, X) antes de trocar o save. Com o jogo aberto, o SaveTide recusa.
- O save atual sempre vai para o cofre antes de ser trocado. A troca só vale no fim: se algo falhar, o save fica como estava.
- Saves grandes precisam de mais memória: abra o SaveTide **segurando R ao iniciar um jogo**. Pelo álbum, o limite é de 40 MB por save.
- No PC, sem emulador de Switch configurado, esses jogos aparecem só para consulta (ver, fixar, anotar e apagar versões).
- Alguns jogos (Animal Crossing, Pokémon e outros com proteção própria) podem recusar um save de outro console. Teste com um jogo simples primeiro.

## Jogos do Switch no emulador do PC (Ryujinx, Eden, Citron, yuzu)

O mesmo save vai do console para o emulador e volta. No cofre, os dois são "Jogos do Switch", pelo ID do jogo.

1. **PC:** Ajustes, Emuladores, "Procurar no PC". Ou "Adicionar", **Jogos do Switch**, e escolha a pasta do emulador (a que tem `bis` ou `nand` dentro; a pasta do programa ou a `portable` também servem).
2. **Usar:** igual aos outros emuladores. Para baixar, abra o jogo uma vez no emulador antes, para ele criar o save.

Só os arquivos do save cruzam. O que é do emulador fica no PC e nunca vai para o console: `.yuzu_save_size`, o `ExtraData` e a pasta de trabalho do Ryujinx. Save states de emulador não ficam na pasta do save, então também não entram. Com mais de um usuário no emulador, vale o que tem mais jogos.

## Atualizações

Ao abrir, o SaveTide consulta a página dele no GitHub. Se houver versão nova, mostra as novidades e pergunta se pode atualizar. Nada é instalado sem a sua confirmação.

- **PC:** Ajustes, Sobre, "Buscar atualização". Atualiza também o `savetide.nro` da pasta `switch`, se ela estiver ao lado do programa.
- **Switch:** Ajustes, Sobre, "Buscar atualização". O app fecha e reabre já na versão nova.

O arquivo baixado só é usado se o SHA-256 bater com o publicado. O aviso ao abrir pode ser desligado nos mesmos lugares.

## Idioma

Português ou inglês, com bandeirinha. Começa no idioma do sistema e cada dispositivo tem o seu.

- **PC:** Ajustes, Aparência e som, Idioma (ou no topo da primeira tela).
- **Switch:** Ajustes, Aparência e som, Idioma (ou **Y** na tela de boas-vindas).

Os textos em inglês ficam em `pc/ui/en.txt`, um por linha, e valem para os dois programas.

## Dispositivos

Em Ajustes, Dispositivos (PC e Switch), aparece quem usa o cofre. Nomes repetidos ganham um código curto, como "Switch (35EA)". **Remover** tira um deles da lista sem perder nada: as versões, anotações e capas que ele enviou passam para o registro de quem removeu, com o nome de quem enviou. Se o SaveTide for aberto nele de novo, ele volta. No PC, o código do Wi-Fi fica recolhido logo abaixo; só quem usa o cofre numa pasta do PC precisa dele.

Perdeu o dispositivo? Remover não basta: tire o acesso dele em `myaccount.google.com/permissions` (os outros vão pedir login outra vez).

## Música de fundo

- **PC:** Ajustes, Aparência e som. Para sozinha quando você troca de janela.
- **Switch:** Ajustes, Aparência e som, Música de fundo: cada toque sobe o volume; depois de 100%, desliga.

É uma peça original, gerada por `tools/music.py` (precisa de Python com numpy e do ffmpeg).

## Velocidade e internet

O PC e o Switch abrem na hora com a última lista conhecida e conferem em seguida, sem travar o app. No Switch, a conferência vai por partes (cofre, depois cada emulador): só o jogo ainda não conferido mostra "Conferindo" e espera; ajustes, versões, capas e os outros jogos seguem livres. O código de cada arquivo fica guardado (`hashes.json`), então só o que mudou é relido. Toda ação relê o cofre antes de decidir. Sem internet, a lista continua na tela com um aviso.

## Para quem distribui: o google.json

É o cadastro do SaveTide no Google. Quem publica o programa faz uma vez; quem usa nunca vê.

1. No Google Cloud, projeto com a Google Drive API ativada e público **Externo**.
2. Em Branding: página inicial, política de privacidade (`index.html` e `privacy.html`, no GitHub Pages) e o domínio delas. Só então "Publicar app" libera.
3. Cliente do tipo **TVs e dispositivos com entrada limitada**. Baixe o `.json` e ponha ao lado do `SaveTide.exe`. O programa copia sozinho para a pasta do Switch.

Com o app publicado e só a permissão `drive.file` (que o Google não classifica como sensível), não há limite de 100 usuários. O que todos dividem é a cota de pedidos por minuto do projeto. Cada pessoa usa a própria conta e o próprio espaço do Drive. Não publique o `google.json` no repositório; ele já está no `.gitignore`.

## Capas dos jogos (SteamGridDB, opcional)

1. No PC: Ajustes, Capas, "Abrir o site". Entre com a conta Steam e gere a chave da API (grátis).
2. Cole a chave e clique em Conectar. O Switch recebe a chave pelo cofre. Sem PC? No Switch, Ajustes, Capas, SteamGridDB, e digite a chave.

As capas são buscadas sozinhas, guardadas no cofre e mostradas em todos os dispositivos. Para escolher outra: "Trocar capa" no PC, ou **ZL** (ou tocar na capa) no Switch. No Switch a janela abre na hora: as miniaturas chegam enquanto você navega, com prévia grande ao lado. Entram capas de qualquer tamanho, as animadas (WebP; animam na capa grande e na prévia, paradas na lista) e, para a capa deitada, os banners largos; as quadradas servem nos dois formatos. A capa automática usa sempre uma estática. Nomes com "×" (como HUNTER×HUNTER) são buscados com "x"; se o save tiver o nome em japonês, busque à mão pelo nome em inglês. A escolha vale em todos os dispositivos. Em Ajustes dá para usar capa em pé, deitada ou a imagem do save.

De onde vem o nome usado na busca:

| Emulador | Origem do nome | Capa automática |
|---|---|---|
| Jogos do Switch | Nome oficial do jogo no console | Sim |
| PPSSPP | Nome oficial gravado pelo jogo no save | Sim |
| PPSSPP save states | Nome do save normal do mesmo jogo | Sim, se houver save normal |
| RetroArch, melonDS, mGBA | Nome do arquivo, sem (USA), [!] etc. | Sim, se o arquivo tiver o nome do jogo |
| DuckStation, PCSX2 | Nome do cartão de memória | Só com um cartão por jogo |
| Dolphin (GameCube) | Pasta única | Não; escolha à mão |

Sem certeza de qual é o jogo, ele prefere ficar sem capa: "God of War" nunca vira "God of War II".

## Outras opções de cofre

- **Pasta no PC:** sem conta nenhuma, mas o Switch só conecta com o PC ligado e no mesmo Wi-Fi.
- **WebDAV:** um "idioma" padrão que várias nuvens falam (Koofr, Nextcloud, NAS). O Google Drive não fala.

**Antes do primeiro teste, faça uma cópia manual das duas pastas SAVEDATA.**

## No dia a dia

Feche o jogo no Switch, abra o SaveTide e aperte **X**. No PC, clique em "Sincronizar tudo" (ou ligue "Baixar sozinho" nos ajustes).

| Switch | Ação |
|---|---|
| A | Ação principal do jogo selecionado |
| X | Sincronizar tudo |
| Y | Versões: A restaura, X fixa, Y anota, − apaga |
| L / R | Filtro: todos, pendentes, cada emulador (a ordem, recentes ou A a Z, fica na lista do ZR e em Ajustes, Comportamento) |
| ZR | Lista: buscar pelo nome, pendentes, cada emulador com seus jogos, atualizar do cofre |
| ZL | Trocar a capa: A usa, L/R troca o formato (em pé, deitada, imagem do save), Y outro jogo ou outro nome, ZL/ZR página |
| + / − | Ajustes (abas no alto; L e R trocam a aba) / sair |

No PC: F5 relê o cofre e Esc fecha janelas. O botão "Recentes"/"A a Z" ao lado dos filtros muda a ordem da lista. O botão de desligar no topo encerra o programa. Em janela estreita, a lista de jogos fica em cima e os ajustes viram abas na horizontal.

## Comandos (terminal)

```
SaveTide.exe                  abre a janela
SaveTide.exe --background     inicia sem janela; o Switch continua conectando
SaveTide.exe --sync           sincroniza tudo uma vez e sai
SaveTide.exe --list           lista os jogos e a situação de cada um
SaveTide.exe --config PASTA   usa outra pasta de configuração
SaveTide.exe --update         busca uma versão nova no GitHub, instala e sai
SaveTide.exe --browser        abre no navegador
SaveTide.exe --version        mostra a versão
SaveTide.exe --help           mostra a ajuda
```

## Como ele decide quem é mais novo

Não é pelo relógio, que pode estar errado no Switch. Cada dispositivo lembra o conteúdo da última sincronização:

- só um lado mudou: esse é o mais novo;
- os dois mudaram: conflito, e quem escolhe é você. O outro save vai para o histórico;
- os horários servem só para mostrar na tela.

## Proteções

- O save atual sempre vai para o cofre antes de ser substituído.
- Cada arquivo é conferido antes de tocar no seu save. Zip danificado é recusado.
- Se a energia cair no meio da troca, ela é desfeita na próxima abertura.
- O PC não baixa saves com o emulador aberto.
- No Drive, o SaveTide só enxerga os arquivos que ele mesmo criou. Versões apagadas vão para a lixeira do Drive.

## Onde ficam as coisas

```
Cofre\saves\ppsspp\Nome do jogo [CÓDIGO]\   todas as versões, em .zip comum
Cofre\devices\                              diário de cada dispositivo
%APPDATA%\SaveTide\                         configuração do PC, cópia da lista e das capas
SD:/switch/savetide/config.json             configuração do Switch
SD:/switch/savetide/cofre.json              cópia da lista, para abrir na hora
SD:/switch/savetide/hashes.json             código de cada arquivo, para reler só o que mudou
```

Pastas do PPSSPP que o Switch procura: `/switch/ppsspp-nx/PSP/SAVEDATA`, `/switch/ppsspp/config/ppsspp/PSP/SAVEDATA` e `/retroarch/cores/savefiles/PPSSPP/PSP/SAVEDATA`, além de uma busca no cartão.

## Limites desta versão

- Saves de "dados do console" (raros) ficam só no Switch; não vão para os emuladores do PC.
- Trocar o tipo de cofre começa um histórico novo; as versões antigas continuam no cofre antigo.
- A conexão Wi-Fi com o PC usa código, mas não é criptografada. Use só na rede de casa.
- A chave do SteamGridDB fica no diário do PC, dentro do cofre.
- O login do Google e as senhas ficam sem criptografia no `config.json` do PC e do cartão SD. Se perder o cartão, remova o acesso em myaccount.google.com/permissions.
- Save states dependem da versão do emulador e ficam desligados por padrão.
- RetroArch: o nome do arquivo e a organização em subpastas precisam ser iguais nos dois dispositivos.
- Android ainda não existe. O núcleo do PC (`pc/core`) foi separado para ser reaproveitado.

## Compilar

```
cd pc      && go run github.com/tc-hib/go-winres@v0.3.3 make
              GOOS=windows go build -trimpath -ldflags "-H windowsgui -s -w" -o SaveTide.exe .
cd switch  && make            (devkitPro com switch-portlibs)
cd pc      && go test ./...   (testes do núcleo)
switch/tests/cross.py         (Switch contra PC, em Linux)
switch/tests/cross_drive.py   (os dois contra um Google Drive simulado)
switch/tests/native.py        (saves dos jogos do Switch, dois consoles simulados)
switch/tests/speed.py         (tempo e número de pedidos das ações comuns)
```

Para publicar uma versão: mude o número em `pc/main.go`, `pc/winres/winres.json`, `switch/Makefile` e `switch/src/main.cpp`, escreva as novidades em `tools/notes.json`, compile, rode `python3 tools/release.py PASTA` e publique os três arquivos no GitHub com a etiqueta `vX.Y.Z`.

Para adicionar um emulador conhecido: uma linha em `pc/core/presets.go` e outra em `presets()`, no fim de `switch/src/core.cpp`, com o mesmo `id`.
