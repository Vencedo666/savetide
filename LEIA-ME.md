# SaveTide 0.7.0 (protótipo)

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

## Atualizações

Ao abrir, o SaveTide consulta a página dele no GitHub. Se houver versão nova, mostra as novidades e pergunta se pode atualizar. Nada é instalado sem a sua confirmação.

- **PC:** Ajustes, Sobre, "Buscar atualização". Atualiza também o `savetide.nro` da pasta `switch`, se ela estiver ao lado do programa.
- **Switch:** Ajustes, "Buscar atualização". O app fecha e reabre já na versão nova.

O arquivo baixado só é usado se o SHA-256 bater com o publicado. O aviso ao abrir pode ser desligado nos mesmos lugares.

## Idioma

Português ou inglês, com bandeirinha. Começa no idioma do sistema e cada dispositivo tem o seu.

- **PC:** Ajustes, Aparência, Idioma (ou no topo da primeira tela).
- **Switch:** Ajustes, Idioma (ou **Y** na tela de boas-vindas).

Os textos em inglês ficam em `pc/ui/en.txt`, um por linha, e valem para os dois programas.

## Dispositivos

Em Ajustes, Dispositivos, o PC lista quem usa o cofre. **Remover** tira um deles da lista sem perder nada: as versões, anotações e capas que ele enviou passam para o registro deste PC, com o nome de quem enviou. Se o SaveTide for aberto nele de novo, ele volta.

Perdeu o dispositivo? Remover não basta: tire o acesso dele em `myaccount.google.com/permissions` (os outros vão pedir login outra vez).

## Música de fundo

- **PC:** Ajustes, Som. Para sozinha quando você troca de janela.
- **Switch:** Ajustes, Música e Volume da música.

É uma peça original, gerada por `tools/music.py` (precisa de Python com numpy e do ffmpeg).

## Velocidade e internet

O PC abre na hora com a última lista conhecida e confere o cofre em seguida. Toda ação relê o cofre antes de decidir. Sem internet, a lista continua na tela com um aviso.

## Para quem distribui: o google.json

É o cadastro do SaveTide no Google. Quem publica o programa faz uma vez; quem usa nunca vê.

1. No Google Cloud, projeto com a Google Drive API ativada e público **Externo**.
2. Em Branding: página inicial, política de privacidade (`index.html` e `privacy.html`, no GitHub Pages) e o domínio delas. Só então "Publicar app" libera.
3. Cliente do tipo **TVs e dispositivos com entrada limitada**. Baixe o `.json` e ponha ao lado do `SaveTide.exe`. O programa copia sozinho para a pasta do Switch.

Com o app publicado e só a permissão `drive.file` (que o Google não classifica como sensível), não há limite de 100 usuários. O que todos dividem é a cota de pedidos por minuto do projeto. Cada pessoa usa a própria conta e o próprio espaço do Drive. Não publique o `google.json` no repositório; ele já está no `.gitignore`.

## Capas dos jogos (SteamGridDB, opcional)

1. No PC: Ajustes, Capas, "Abrir o site". Entre com a conta Steam e gere a chave da API (grátis).
2. Cole a chave e clique em Conectar. O Switch recebe a chave pelo cofre.

As capas são buscadas sozinhas, guardadas no cofre e mostradas em todos os dispositivos. Para escolher outra: "Trocar capa" no PC, ou **ZL** (ou tocar na capa) no Switch. A escolha vale em todos os dispositivos. Em Ajustes dá para usar capa em pé, deitada ou a imagem do save.

De onde vem o nome usado na busca:

| Emulador | Origem do nome | Capa automática |
|---|---|---|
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
| L / R | Filtrar por emulador |
| ZL | Trocar a capa: A usa, X muda o formato, Y busca outro nome, L/R outro jogo, ZR mais opções, − imagem do save |
| ZR | Reler o cofre |
| − / + | Ajustes / sair |

No PC: F5 relê o cofre e Esc fecha janelas.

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
```

Pastas do PPSSPP que o Switch procura: `/switch/ppsspp-nx/PSP/SAVEDATA`, `/switch/ppsspp/config/ppsspp/PSP/SAVEDATA` e `/retroarch/cores/savefiles/PPSSPP/PSP/SAVEDATA`, além de uma busca no cartão.

## Limites desta versão

- A atualização e a troca de capas no Switch só foram testadas com simulação.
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
switch/tests/speed.py         (tempo e número de pedidos das ações comuns)
```

Para publicar uma versão: mude o número em `pc/main.go`, `pc/winres/winres.json`, `switch/Makefile` e `switch/src/main.cpp`, escreva as novidades em `tools/notes.json`, compile, rode `python3 tools/release.py PASTA` e publique os três arquivos no GitHub com a etiqueta `vX.Y.Z`.

Para adicionar um emulador conhecido: uma linha em `pc/core/presets.go` e outra em `presets()`, no fim de `switch/src/core.cpp`, com o mesmo `id`.
