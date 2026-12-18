# TP4Droid

**[English](README.md)** · Português (Brasil)

Quatro jogos de corrida de 16 bits no Android, rodando nativamente: **Top Gear**,
**Top Gear 2** e **Top Gear 3000** de Super Nintendo, e **Top Gear 2** de Mega Drive. O Top
Gear original, sempre dividido em dois, [agora ocupa a tela inteira](#top-gear-em-tela-única). E
os quatro ganham tela larga de verdade, corridas para dois pelo Wi-Fi, controles de toque e menus
em português e inglês, e rodam a até 120 fps.

![TP4Droid](branding/banner.png)

> **Os jogos não vêm incluídos.** Você precisa das suas próprias ROMs: veja
> [As ROMs](#as-roms). Este é um projeto de fã, sem afiliação nem endosso da Kemco, da Gremlin
> Graphics, da Vic Tokai, da Nintendo ou da Sega. Top Gear é marca dos seus donos.

## Telas

| | |
|---|---|
| ![O launcher](docs/screenshots/launcher-pt-br.png) | ![Top Gear](docs/screenshots/top-gear.png) |
| O launcher | Top Gear |
| ![Top Gear 2](docs/screenshots/top-gear-2.png) | ![Top Gear 3000](docs/screenshots/top-gear-3000.png) |
| Top Gear 2 | Top Gear 3000 |
| ![Top Gear 2 de Mega Drive](docs/screenshots/top-gear-2-mega-drive.png) | ![Uma corrida para dois no Mega Drive](docs/screenshots/two-players.png) |
| Top Gear 2 (Mega Drive) | Dois jogadores, Mega Drive |

## Top Gear em tela única

O Top Gear original **sempre divide a tela em duas, mesmo quando você joga sozinho**: você corre
na metade de cima, e a de baixo é do seu rival, controlado pelo computador. No Super Nintendo não
havia como desligar isso.

Aqui, a corrida é toda sua. A sua visão ocupa a tela inteira, e em tela larga:

| | |
|---|---|
| ![O original: o rival ocupa a metade de baixo](docs/screenshots/top-gear-original-split.png) | ![TP4Droid: o mesmo momento, em tela única](docs/screenshots/top-gear-single-screen.png) |
| O original, com 1 jogador: metade da tela é do rival | O mesmo momento no TP4Droid |

Não é a metade de cima ampliada: a pista, o cenário e os carros são desenhados de novo para a
altura toda. Essa visão vem do [Top Gear PC](https://github.com/thebradshaw/topgear-pc), e é um
dos grandes atrativos daquele projeto. Aqui ela já vem ligada, e as opções trazem a tela dividida
de volta se você sentir falta.

Sem a segunda tela, o rival deixa de estar à vista o tempo inteiro. Por isso criamos
[novas formas de acompanhá-lo](#de-olho-no-rival).

Os outros três jogos já usavam a tela cheia para um jogador.

## Baixar

Pegue o APK na [versão mais recente](../../releases/latest). Ele precisa do Android 7.0 ou mais
novo, num aparelho ARM de 64 bits. As próximas versões podem ser instaladas por dentro do app.

## Como funciona

Os jogos de Super Nintendo são baseados no
[Top Gear PC](https://github.com/thebradshaw/topgear-pc), de Chris Bradshaw: as corridas foram
reescritas em C e leem os gráficos, os sons e as músicas da sua ROM. Os menus e algumas rotinas
ainda rodam o código original num emulador embutido. O jogo de Mega Drive foi
[feito do zero](#o-jogo-de-mega-drive-feito-do-zero).

É isso que permite a tela larga e as taxas de quadros altas: a pista, os carros e o cenário são
desenhados de verdade, além das bordas originais e entre os quadros originais. A imagem não é
esticada.

## O jogo de Mega Drive: feito do zero

O Top Gear PC só cobre os jogos de Super Nintendo. Tudo o que faz o de Mega Drive rodar foi
criado para este projeto, partindo do nada:

- **O nosso próprio Mega Drive.** Os dois processadores (68000 e Z80), o chip de vídeo e os dois
  chips de som (YM2612 e PSG) foram escritos a partir da documentação pública do hardware. Não
  há código de nenhum outro emulador nele.
- **A corrida reescrita em C.** A pista, os carros, as batidas, o cenário e o clima foram
  traduzidos do código original do 68000 e conferidos contra ele, com os dois rodando lado a
  lado. É o que dá à corrida a tela larga e até 120 fps.
- **O que não foi reescrito roda no nosso Mega Drive.** Os menus e as corridas para dois ainda
  usam o código original da sua ROM.

### Música e efeitos sonoros ao mesmo tempo

No console original era preciso escolher. O menu SOUND oferece música ou efeitos sonoros nas
corridas, nunca os dois.

Como a máquina inteira é nossa, deu para acrescentar algo que o console nunca teve: **um segundo
conjunto de hardware de som**. Um toca o motor, os pneus e as batidas, como o jogo pede. O outro
toca a música da própria corrida, tirada da sua ROM, com o mesmo driver de som. Os dois são
misturados, e enfim dá para correr com tudo ligado.

Vem ativado, e pode ser desligado nas opções. É esse mesmo tocador que leva a trilha do Mega
Drive para o Top Gear 2 de Super Nintendo.

## O que ele tem

| | Top Gear | Top Gear 2 | Top Gear 3000 | Top Gear 2 (Mega Drive) |
|---|:-:|:-:|:-:|:-:|
| Corridas em tela larga | ✔ | ✔ | ✔ | ✔ |
| [Tela única para 1 jogador](#top-gear-em-tela-única) | **novo** | como no original | como no original | como no original |
| Alta taxa de quadros, até 120 fps | ✔ | ✔ | ✔ | ✔ |
| 2 jogadores pelo Wi-Fi | ✔ | ✔ | ✔ | ✔ |
| Salvamento automático e Continuar campeonato | ✔ | ✔ | ✔ | ✔ |
| Controles modernos (direção e gatilhos analógicos) | ✔ | ✔ | ✔ | ✔ |
| Seta para carros que se aproximam por trás | ✔ | ✔ | ✔ | ✔ |
| Textos do jogo em português | ✔ | ✔ | ✔ | ✔ |
| Carro fantasma | ✔ | ✔ | ✔ | |
| RetroAchievements (modo casual) | ✔ | ✔ | ✔ | ✔ |
| Contador de voltas e rival em destaque | ✔ | | | |

E também:

- **A trilha sonora do Mega Drive no Top Gear 2 de Super Nintendo**, com o motor e os efeitos
  sonoros do SNES. Importe a ROM do Mega Drive e ative.
- **[Música junto com os efeitos sonoros](#música-e-efeitos-sonoros-ao-mesmo-tempo)** no jogo
  de Mega Drive, que originalmente toca um ou outro.
- **Controles de toque** que você move, redimensiona, esconde ou duplica, num editor de layout.
- **Todos os botões podem ser trocados**, e o controle vibra nas batidas e no nitro.
- **Filtros**: pixels nítidos, bordas suaves ou scanlines, além de cores de TV e 4:3 ou 8:7.
- **Um launcher feito para controles**, que funciona igualmente bem por toque.

## De olho no rival

No Top Gear original, a metade de baixo da tela mostrava o seu rival o tempo todo: onde ele
estava, como ia na corrida, quando parava para reabastecer. A passagem para a
[tela única](#top-gear-em-tela-única) tirou isso, então criamos algo para pôr no lugar:

- **Uma estrela sobre o carro do rival**, da largada à perseguição, para você distingui-lo dos
  outros.
- **O aviso RIVAL NO BOX** (RIVAL IN PIT em inglês) pisca na tela enquanto ele reabastece.

Os dois dividem uma chave nas opções. Também acrescentamos dois extras:

- **Uma seta para quem está prestes a te ultrapassar**, do lado por onde o carro vem, mais forte
  quanto mais perto ele chega. Vale para os quatro jogos e tem a sua própria chave.
- **Um P amarelo no mapa do Top Gear**, mostrando onde ficam os boxes nas pistas que têm pit stop.

| | |
|---|---|
| ![Seta laranja: um carro chegando pela esquerda](docs/screenshots/overtaking-arrow.png) | ![Rival nos boxes, e o P no mapa](docs/screenshots/rival-in-pit.png) |
| Seta laranja: um carro chegando pela esquerda | Rival nos boxes, e o P no mapa |
| ![A estrela sobre o rival, na largada](docs/screenshots/rival-star-grid.png) | ![A mesma estrela, na perseguição](docs/screenshots/rival-star-race.png) |
| A estrela sobre o rival, na largada | A mesma estrela, na perseguição |

## Controles de toque, e o editor deles

No celular, cada console tem o seu controle: o do SNES com os quatro botões coloridos, e o do
Mega Drive com o direcional redondo e os botões A, B e C. Com um controle conectado, eles somem
sozinhos.

No editor você arrasta os botões para onde quiser, faz pinça para mudar o tamanho, esconde os que
não usa e duplica os que mais usa. Cada controle guarda o seu próprio layout.

| | |
|---|---|
| ![Controle de SNES](docs/screenshots/touch-snes.png) | ![Controle de Mega Drive](docs/screenshots/touch-mega-drive.png) |
| Controle de SNES | Controle de Mega Drive |
| ![O editor, no SNES](docs/screenshots/touch-editor-snes.png) | ![O editor, no Mega Drive](docs/screenshots/touch-editor-mega-drive.png) |
| O editor, no SNES | O editor, no Mega Drive |

## Os jogos em português

Não é só o app: os quatro jogos estão traduzidos para o português do Brasil, com acentos e no
letreiro original. O idioma é escolhido nas opções, e a sua ROM não é alterada.

| | |
|---|---|
| ![Menu principal, Top Gear 2](docs/screenshots/portuguese-menu.png) | ![A pista](docs/screenshots/portuguese-track.png) |
| Menu principal, Top Gear 2 | A pista |
| ![A loja](docs/screenshots/portuguese-shop.png) | ![A corrida](docs/screenshots/portuguese-race.png) |
| A loja | A corrida |

## As ROMs

Só estas versões funcionam. Você precisa de pelo menos uma; o app reconhece cada uma pelo
conteúdo, então o nome do arquivo não importa.

| Jogo | Tamanho | SHA-256 |
|---|---|---|
| Top Gear (USA), SNES | 524.288 bytes | `ca9889f17f184b3d99a2eaaa82af73e366f03ed00313fdd369e5e023b208e788` |
| Top Gear 2 (USA), SNES | 1.048.576 bytes | `76b2702c4be8b668c1017f2817c280283c275eaa41535bf6ffa2b8d2220b68c6` |
| Top Gear 3000 (USA), SNES | 1.048.576 bytes | `6be49983976564f1fd9eff2f14f5bb41d3a0ff48573e39318088ecce286aca62` |
| Top Gear 2 (USA), Mega Drive / Genesis | 1.048.576 bytes | `b41909d53090e28c1d1e50941dad01676dd3d19caf26c75f66aac6a3ad689ba6` |

No app, escolha **Importar ROM** e aponte os arquivos, ou um .zip com eles. Um cabeçalho de
copiador de 512 bytes é retirado sozinho. O chip DSP-4 do Top Gear 3000 já está embutido, então
ele não precisa de nenhum arquivo extra.

Por favor, não peça ROMs aqui.

## Dois jogadores pelo Wi-Fi

1. Ponha os dois aparelhos no mesmo Wi-Fi, cada um com o TP4Droid e a mesma ROM.
2. Num deles, abra **2 jogadores** e crie a corrida. Ele é o jogador 1.
3. No outro, abra **2 jogadores** e escolha a corrida na lista. Ele é o jogador 2.
4. Escolha 2 jogadores no menu do próprio jogo.

Funciona só na rede local, não pela internet. Cada aparelho mantém as suas configurações de
vídeo; as de gameplay são as do aparelho que criou a corrida.

Cada jogador tem a sua própria visão, a tela inteira como na corrida de um jogador, com a visão
do outro numa janela pequena no alto. No menu de pausa dá para escolher também só a sua visão,
ou as duas metades como no original, até no meio da corrida.

| Jogador 1, tela larga (Retroid Pocket 6) | Jogador 2, 4:3 (Retroid Pocket Nova) |
|---|---|
| ![A visão do jogador 1, com a do jogador 2 na janela](docs/screenshots/wifi-own-view-widescreen.png) | ![A visão do jogador 2, com a do jogador 1 na janela](docs/screenshots/wifi-own-view-4-3.png) |

## Controles

O direcional ou o analógico esquerdo vira o carro. Com os controles modernos ligados, o gatilho
direito acelera e o esquerdo freia, na medida em que são apertados. Os outros botões seguem o
controle original e podem ser trocados em **Controles**.

No jogo, **Select + Start**, **L3 + R3** ou o Voltar do Android abre as opções. Com os controles
de toque, use MENU.

## Privacidade

Não há anúncios nem rastreamento. O app usa a internet para duas coisas: ver se há versão nova
no GitHub, e o RetroAchievements, só se você entrar na sua conta. A sua senha vai apenas para o
retroachievements.org e não é guardada.

## Limites conhecidos

- As corridas do Top Gear 3000 se movem 30 vezes por segundo, contra cerca de 20 no original, e o
  código dele não vai além disso. A alta taxa de quadros desenha os quadros do meio.
- Top Gear 3000 pelo Wi-Fi: ainda podem aparecer algumas falhas visuais que a corrida de 1 jogador
  não tem mais (árvores aparecendo e sumindo, pequenas marcas na grama e, em tela larga, a pista se
  partindo nas curvas). Estamos investigando.
- Só as versões americanas dos jogos são aceitas.
- Testado num Retroid Pocket 6 e num Retroid Pocket Nova. Se algo estiver errado no seu
  aparelho, [abra uma issue](../../issues) com o modelo e a versão do Android.

## Compilar

É preciso o JDK 17 e o Android SDK, com o NDK 27.2.12479018 e o CMake 3.31.6. Veja
[android/README.md](android/README.md) (em inglês).

```bash
cd android && ./gradlew assembleRelease
```

## Créditos

- **Port para Android**, e o port do **jogo de Mega Drive**: cricastrocoli.
- **[Top Gear PC](https://github.com/thebradshaw/topgear-pc)**, em que os jogos de Super
  Nintendo se baseiam: Chris Bradshaw (thebradshaw). Obrigado por concordar com este port e por
  escolher uma licença livre.
- **[LakeSnes](https://github.com/angelo-wf/LakeSnes)**, o núcleo do emulador de Super
  Nintendo: angelo_wf.
- **[SDL](https://libsdl.org)** e **[rcheevos](https://github.com/RetroAchievements/rcheevos)**.

Feito com auxílio de IA generativa: Claude Code (Anthropic) em todo o projeto, e DeepSeek no jogo
de Mega Drive.

## Licença

O código do TP4Droid é software livre sob a
[GNU General Public License, versão 3](LICENSE) (GPL-3.0-only). Os jogos, seus gráficos, músicas
e nomes não são cobertos por ela e não estão aqui. As bibliotecas mantêm as próprias licenças:
veja [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
