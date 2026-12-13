# Fase 27 — Inventário da GUI (Scaleform `.gfx`)

Status: inventário completo e leitor de contêiner/tags em Python
(`native/tools/scan_gfx.py`). A renderização (formas, texto, imagens) ainda não
existe — é o próximo bloco.

## Inventário da instalação

Índice completo: **225.128 nomes**, 55 extensões. Recursos relevantes para UI:

| extensão | nº | o que é |
|----------|----|---------|
| `.gfx` | 68 | filmes Scaleform da interface (menu, HUD, diálogo, mapas) |
| `.ttf` | 2 | `nogard.ttf`, `nogard_text.ttf` (fonte solta em `gui.erf`) |
| `.xml` | 702 | descritores de material (`*.mat.xml`), estados (`*.sta.xml`) e atlas de textura (`atl_*_dat.xml`) |
| `.dds` | 39.839 | texturas, incluindo atlas de UI |
| `.gda` | 3.488 | tabelas 2DA |
| `.fxo` / `.fxe` | 544 / 59.634 | efeitos (VFX), não são UI |

Não há `.swf`, `.gui`, `.bik` nem extensão de áudio no índice. Ou seja:

- a interface é **toda Scaleform GFx** (68 filmes), inclusive `mainmenu.gfx`,
  `startmenu2.gfx`, `optionsmenu.gfx`, `credits.gfx`, `login*.gfx`;
- não há vídeo Bink indexado — a abertura não depende de decodificador de vídeo;
- não há banco de áudio indexado (a ser investigado à parte).

## Formato do `.gfx`

`mainmenu.gfx` começa com `CFX\x08` + `u32` (tamanho descomprimido) e um stream
zlib. O payload descomprimido é um **SWF sem cabeçalho**: começa direto no RECT
da moldura, seguido de frame rate (8.8 fixo), contagem de quadros e a lista de
tags SWF padrão + extensões GFx (`>= 1000`).

Exemplo (`mainmenu.gfx`): 60 fps, 10 quadros, 147.456 B descomprimidos, 276
tags — `DefineSprite=92`, `ExportAssets=65`, `DoInitAction=65`,
`DefineShape=12` (+2/3), `GfxExternalImage=11`, `DefineEditText=4`.

Símbolos exportados: `__Packages.MainMenu`, `__Packages.GUISystem`,
`__Packages.SoundEvents`, `Background`, `LoginWidget`, `PushButton*`,
`Scrollbar*`, `TextField`. `startmenu2.gfx` (274 quadros) exporta os botões de
módulo e os fundos `dxt1_cloud*.jpg/png` — o plano de fundo do menu é 2D (imagens
GFx), não uma cena 3D.

Fontes: `fonts_xx-xx.gfx` por idioma (contêm `DefineFont3`), mais `nogard.ttf`.
Atlas: `atl_startmenu2_dxt1_dat.xml` / `atl_startmenu2_dxt5_dat.xml` mapeiam
`startmenu2_*.dds`. Materiais de UI: `guimaterial.mat.xml`, `guiquadmaterial`,
`mixgui*` (shaders de quad).

## Leitor (`native/tools/scan_gfx.py`)

- `decompress_cfx`: valida `CFX`, infla o zlib.
- `read_header`: fps, quadros, offset das tags.
- `iter_tags`: tags curtas/longas até `End`.
- `exports`: `ExportAssets` (id + nome) e `SymbolClass`.
- `--gfx <nome>`: detalha um filme; sem argumento, varre os 68.

Varredura: **68 arquivos, 0 erros, 38.459 tags**;
`DefineSprite=8.683`, `PlaceObject2=6.374`, `ShowFrame=6.304`,
`ExportAssets=5.256`, `DoInitAction=5.045`, `DefineShape=2.427` (+106 `Shape3`),
`GfxExternalImage=2.014`, `DefineEditText=706`.

Testes: `tests/test_gfx.py`.

## Plano para a primeira tela

1. **Feito**: contêiner `CFX`, cabeçalho e tags.
2. Formas: `DefineShape/2/3/4` (edge lists) → triângulos com fill/bitmap.
3. Sprites: `DefineSprite` + `PlaceObject2/3` (matriz, profundidade, ratio).
4. Texto: `DefineEditText` + `DefineFont3`/`DefineFont2` (glifos) ou `nogard.ttf`.
5. Imagens externas: `GfxExternalImage` + `atl_*_dat.xml` + `.dds`.
6. Rasterizar com o z-buffer existente (quad 2D) → PNG do `mainmenu.gfx`.
7. Depois: entrada/estado do menu, som e o restante do front-end.

## Leitor de quadro (em andamento)

`src/dao_port/gfx.py` implementa o caminho `CFX`→SWF→tags, listas de exibição
(`DefineSprite`/`PlaceObject2`), formas com preenchimento sólido (parcial),
imagens externas (`GfxExternalImage`, id + largura/altura + nome) e um
rasterizador em software (preenchimento par-ímpar com alpha e amostragem afim de
imagem), com escrita de PNG. `native/tools/render_gfx.py` renderiza o primeiro
quadro e `--contact` monta uma folha com as imagens do filme.

Verificado com sucesso:

- `GfxExternalImage` lido corretamente (ex.: `MainMenu_I1C.dds`, 294×57);
- nomes resolvidos pelo atlas `atl_shared_dxt5_dat.xml` → páginas
  `atl_shared_dxt5_*.dds`, recortadas e decodificadas;
- folha de contato do `mainmenu.gfx`: 10 imagens, 1413×1688, mostrando a arte
  real do menu (barras de botão, filigranas, emblema) —
  `native/build/scratch/mainmenu_images.png`.

Ainda **não** renderiza o quadro do menu: a decodificação de formas está
parcial. Diagnóstico em 476 `DefineShape` das 68 películas: 85 produzem
polígonos, 391 ficam vazias, 1.220 estouram o bitstream e ~300 caem em códigos
de preenchimento inesperados (0x14, 0xd5, …). Ou seja, o alinhamento/leitura dos
registros de forma (e dos preenchimentos bitmap/gradiente) ainda não está
correto; sem isso, o `mainmenu.gfx` rende só o fundo.

Próximo passo: corrigir o parsing dos registros (`SHAPERECORD`,
`FILLSTYLEARRAY`) contra a especificação, desenhar preenchimentos bitmap pelo
atlas e depois texto (`DefineEditText`/`DefineFont3`).

Diagnóstico de um caso isolado (shape 10, quadrado 64×64 verde do
`mainmenu.gfx`): preenchimentos e `NUMFILLBITS` batem (1 fill RGB 0,204,0;
fb=1, lb=0) e o `MoveTo` decodifica exatamente (1280,1280), o canto inferior
direito. A primeira aresta deveria ser δx = −1280 (0xB00 em 12 bits), e esse
padrão aparece no bitstream **exatamente 2 bits depois** de onde o cabeçalho da
aresta (tipo 1 + reta 1 + `NumBits` 4) termina.

Experimento dos 2 bits: aplicado sobre as **2.424** formas das 68 películas.
Pular 2 bits no cabeçalho da aresta piora o resultado (227 → 171 formas com
pontos; 40 → 46 fechadas) e alinhar a matriz dos preenchimentos ou usar RGBA na
v1 não muda nada. Hipótese rejeitada; o desvio visto no shape 10 é local, não
global.

Pivô pragmático: os **cabeçalhos** de forma (bounds + `FILLSTYLEARRAY`) são
confiáveis, e os ids de preenchimento bitmap batem com os ids de
`GfxExternalImage` (ex.: forma 29 → bitmap 28, bounds 5880×1140 = 294×57 px).
O leitor agora guarda bounds e fills mesmo quando o registros estouram e compõe
cada bitmap sobre o retângulo de bounds. O primeiro quadro do `mainmenu.gfx`
passa a mostrar os ornatos laterais espelhados e uma barra inferior, mas ainda
sem painel central, botões e texto — falta decodificar de fato os registros de
aresta e a matriz do preenchimento bitmap. Artefato:
`native/build/scratch/mainmenu.png`.

## Harness de regressão

`native/tools/check_gfx_shapes.py` varre as 68 películas e mede o decodificador
de formas: quantas chegam ao `End`, quantas produzem polígonos, quantos polígonos
fecham e a distribuição de erros.

Estado atual (após a correção das arestas):

    shapes 2461 · complete 2286 (92.9%) · with_polygons 551 · closed 550
    codes 2=2292 32=101 83=37 22=31
    errors overrun x72 | fill 0xb7 x17 | 0x1 x9 | 0xa0 x8 | 0x80 x5 ...

**Causa raiz encontrada**: a aresta reta do SWF carrega `GeneralLineFlag` e, se
ele for 0, um `VertLineFlag`; o delta do eixo que não muda **não é gravado**.
O leitor lia sempre dois deltas, o que desalinhava o bitstream em quase todas as
formas. Com a regra correta, o shape 10 (quadrado 64×64) decodifica exatamente os
quatro pontos do SVG do FFDec.

Como foi encontrado: leitura da implementação de referência do JPEXS/FFDec
(`StraightEdgeRecord`/`StyleChangeRecord`, LGPL) **apenas como fato de formato**;
o código do port é próprio. O harness e os SVGs exportados servem de teste de
regressão.

Resultados negativos anteriores (mantidos para não repetir): contagens estendidas
em little-endian, alinhamento de `NEWSTYLES`, largura fixa do índice de
preenchimento e pular 2 bits na aresta — nenhum melhorava o índice.

Restante (7%): formas com line styles de v4 (`DefineShape4`) e alguns
preenchimentos não sólidos ainda caem em códigos inesperados (0xb7, 0xa0, 0x80).

## Oráculo externo (FFDec) e o que ele revelou

O decodificador de formas foi comparado com o FFDec/JPEXS 21.0.0 (Java),
instalado apenas em `native/build/scratch/tools/` (fora do git). Fluxo:

    # 1. reconstruir SWFs a partir do contêiner CFX
    native/tools/extract_gfx.py "<root>" mainmenu.gfx mainmenu.swf
    native/tools/extract_gfx.py "<root>" gfxfontlib.gfx gfxfontlib.swf   # import de fontes

    # 2. exportar oráculos
    java -jar ffdec.jar -export frame  out/frames  mainmenu.swf
    java -jar ffdec.jar -export shape  out/shapes  mainmenu.swf
    java -jar ffdec.jar -export script out/scripts mainmenu.swf

Achados:

- o import `gfxfontlib.swf` precisa estar ao lado do arquivo (senão o FFDec
  pergunta pelo arquivo); reconstruí-lo resolve.
- **os quadros estáticos são placeholders**: o FFDec renderiza o frame 1 como
  blocos vermelhos, não como menu. O menu é montado em ActionScript 2 em tempo
  de execução.
- `-export script` produz **92 scripts AS2**, incluindo `__Packages/MainMenu.as`
  (`class MainMenu extends Scene`), `__Packages/GUISystem.as` e o framework
  `GUI.FocusContainer.*`. `MainMenu.StartScene_Default` cria contextos,
  contêineres geométricos e chama `ExternalCommands.*` (API do motor).
- `-export shape` dá a geometria exata por forma (ex.: `10.svg` = quadrado
  64×64 `#00cc00`, deltas −1280,0 / 0,−1280 / +1280,0 / 0,+1280 em twips), que
  serve de oráculo para corrigir `SHAPERECORD`.

Consequência de escopo: a tela inicial depende de (a) renderizar formas/texto e
(b) interpretar AS2 (ou reimplementar o framework `GUI.FocusContainer` e a API
`ExternalCommands`). Não é apenas um problema de formato.

## Texto (`DefineEditText` / `DefineFont3`)

- `parse_edit_text` está verificado por teste (id, bounds, flags de 16 bits,
  fontId, altura, cor RGBA, layout, texto). No `mainmenu.gfx` há 4 campos, ex.:
  `?LOGIN?` em markup `<p align="left"><font face="$TitleFont" …>`, fonte 6.
- Fontes vêm por import: `ImportAssets2` → `gfxfontlib.swf`; `link_imports`
  mapeia `$TitleFont` (id 1) e `$BodyFont` (id 2) da biblioteca. Corrigido o
  defeito de offsets **UI32 little-endian** (a fonte id 1 não parseava).
- `parse_font` extrai glifos (shape records, sem arrays de estilo), tabela de
  códigos, avanços e `ascent/descent`; unidade de em = 20480 para `DefineFont3`.
- **Pendente**: a geometria dos glifos está resolvida — os offsets da fonte são
  relativos ao **início da tabela de offsets** (não ao início da tag) e a tabela
  de códigos à mesma base; os glifos usam `numFillBits=1/numLineBits=0` e **Y
  cresce para baixo**. `L` = 268 pontos, `M` = 722; um teste de desenho produz
  2.098 pixels numa tela de prova. No quadro estático do `mainmenu` não aparece
  texto: os dois campos alcançáveis são markup (`?LOGIN?`) do widget de login,
  provavelmente ocultos no frame 0. Falta tratar alinhamento/margens, kerning e
  `<font size/color>` do markup.
- **Bug encontrado no caminho**: `DefineSprite` perde o estado entre frames —
  corrigido: `PlaceObject2`/`3` sem personagem (moves) passaram a fazer merge no
  slot em vez de substituí-lo (`has_character/has_matrix/has_ratio`), e o
  `char 0` desapareceu (mainmenu 0/407, load_town 0/4728, load_light 0/96).
- **UI a partir do próprio timeline (rumo ao 1:1)**: as posições não são
  inventadas — os clipes já estão no filme (`ResumeGame_mc`, `SaveGame_mc`, …) e
  o AS2 só faz `SetText(Localization.Strings.LOC_*)`. `Placement` agora carrega
  o **nome de instância** (PlaceObject2/3 `HasName`) e `_draw_display` aceita
  `labels` (substitui o texto pelo nome do ancestral) e `frame_overrides`
  (escolhe o frame do sprite, ex. `Menu_mc` frame 12, onde o menu já deslizou).
  Corrigido também o erro de unidades: matrizes vinham em twips e os pontos já
  em pixels, o que jogava texto/objetos aninhados para fora da tela.
  Resultado verificado em `mainmenu.gfx` (é o menu de pausa, não a tela título):
  seis botões nas posições do timeline, rótulos vindos do **talk table**
  (`Resume Game`, `Save Game`, `Load Game`, `Options`, `Player Profile`,
  `Exit Game`). Pendente: retângulo preto (fill de bitmap sem geometria) e o
  widget de login no canto.
- **Tela título** é `startmenu2.gfx`: botões New Game/Load Game/Options/DLC/
  Credits/Quit (`StartMenu.as`). Verificada por render: fundo (nuvens + espada),
  logo e rótulos nas posições do timeline. No caminho foram corrigidos: nomes de
  imagem GPEX (duas strings com tamanho — origem + página do atlas), frames do
  root (274; o laço reutilizava `frame_count` do `DefineSprite`), e
  **color transform** (`CXFORMWITHALPHA`: alpha mult/add por placement, herdado).
  Como a revelação do menu é tween de AS2, o frame estático usa overrides de
  estado (`BlackContainer` 0, botões/logo 1) documentados no perfil.
- **Máscaras e blend**: implementados `ClipDepth` (PlaceObject2/3; o intervalo
  de profundidades mascarado é renderizado num buffer e composto pela cobertura
  do shape-máscara) e `BlendMode` (`multiply`/`screen`/`add`) em imagens e no
  preenchimento por bitmap. Ainda assim o logo do `startmenu2.gfx` sai sobre um
  retângulo bege: ele é o shape 179 com fill de bitmap `startmenu2_IB2.dds`
  (sem alfa no atlas e sem blend no placement); forçar `multiply` **não**
  resolveu — é uma máscara de alfa em outro nível (provavelmente o sprite
  `LogoG_mc` recortado por `182`/`181`, que é outra animação). Pendente.
- **Bitmap fills: geometria resolvida (97,9%)**. Causa raiz do desalinhamento: o
  `LINESTYLEARRAY` começa em **fronteira de byte**, então sobram até 4 bits de
  padding após a última MATRIX de fill (o shape 207 dava `numFillBits=0`).
  Corrigido `_read_styles_stream` (align antes do line count e no fim) e o
  `StateNewStyles` (align + `close_all()` antes de trocar a tabela de fills).
  Harness: **2.410/2.461 completos (97,9%)**, **2.390 com polígonos** (era 551),
  2.389 fechados; shape 207 agora bate com o SVG do FFDec (quatro faixas com
  bitmaps 2/3/4). Teste unitário cobre o padding.
- **Compositing por bitmap agora usa MATRIX + stencil (e funciona)**. O erro
  final era de unidade: a MATRIX do fill está em twips, então em espaço de
  pixel ela precisa ser dividida por 20 em **todos** os termos (a,b,c,d,tx,ty),
  não só na translação. Com isso o fundo do `startmenu2` (quatro faixas de atlas
  escaladas ≈24,4 para caber em 2.495 px) volta a cobrir o palco, e o cenário
  (nuvens, penhasco, espada) aparece no frame estático. Resta o retângulo
  branco atrás do logo (`startmenu2_IB2.dds`), que é arte/blend específico do
  logo, não do compositing.
- **Camada branca atrás do logo (nuvem)**: `dxt1_cloud2.png` não é matte uniforme
  (média 125, 34% dos pixels >235) e o placement é um `PlaceObject2` **sem**
  blend nem color transform, então desenhá-la opaca é o que o SWF diz. Forçar
  `multiply` remove a faixa branca (2.656 → 143 px claros no topo) mas escurece
  a cena; nenhum script AS2 menciona `blendMode`. Hipótese: a camada é um matte
  de nuvem usado pelo runtime/shader, não pelo display list. Faixa branca atual:
  bbox 246..1022 × 0..274, coincidindo com a banda de cloud2 esticada.
- **Estados de botão**: `RollOver_mc` é a arte do estado normal (contém o
  `ButtonText_MC`); `Down_mc`/`Disable_mc` são sobreposições que o AS2 liga por
  estado. O render usa `hidden` para Down e `only_under` para desenhar
  `Disable_mc` apenas sob `LoadGameButton` (sem save), mais `dimmed` para o
  texto. Também corrigido: `align=1` (direita) agora posiciona o texto (antes só
  `align=2` era tratado) e o rótulo injetado usa o dourado do tema em vez da cor
  do markup-template (`#331a00`). Resultado verificado: lista dourada,
  alinhada à direita dentro das barras, com "Load Game" esmaecido.
- **Foco/hover**: o brilho dourado é o **último frame** da arte do botão (sprite
  `140`, frame 13, onde entra o clipe 139). Implementado `focus=(ancestral,
  {char: frame})` e o perfil usa `NewGameButton` → frame 13, reproduzindo o
  realce da primeira entrada.
- **Resolução/16:9**: `menu_shell --size 1920x1080` renderiza no palco alvo com
  os comportamentos equivalentes a `ScaleToScreen` (fundo esticado) e
  `AlignedLayout` (`StartButtons` canto inferior direito, login inferior
  esquerdo), usando o delta entre o palco autorado (1024×768) e o alvo. Sem o
  `--size` o filme continua nativo. `--stretch` faz reamostragem bilinear
  (`resize_rgba`) quando se quer apenas escalar.
- **Comparação com screenshot retail (16:9, grade 48×27)**: diferença média por
  canal 18/255 com `Cloud2_mc` oculto. Alternativa `multiply` na camada de
  nuvem baixa para 14,7, mas deixa uma borda retangular visível no céu (a
  textura não cobre o palco), então a escolha foi ocultar. Regiões: esquerda
  41 vs 35, topo-direito 58 vs 27 (céu mais claro — provável gamma/vignette do
  console), base 11 vs 7.
- **FFDec como oráculo do quadro estático**: a exportação de frames do
  `mainmenu.gfx` sai como retângulos vermelhos/cinza chapados — o FFDec também
  não resolve as imagens externas da GFx (fills de bitmap viram placeholders).
  Ou seja, a geometria (dois blocos espelhados) bate com o nosso render, mas
  nenhum dos dois reproduz a arte final: o conteúdo real é montado por AS2.

## Distância até a tela inicial

- O formato da UI está identificado e o stream de tags é legível; falta o
  renderer de formas/texto/imagens (o maior bloco).
- Não há vídeo nem áudio indexados: o "boot" visual não depende de Bink; o som do
  menu fica para depois.
- Com o renderer 2D, um quadro estático do `mainmenu.gfx` é o primeiro artefato
  verificável da tela inicial.

## Desempenho do renderizador Python

Medição de `menu_shell.py --mode start` (1024×768, palco `startmenu2`, 20 páginas
de atlas):

| etapa | tempo |
|---|---|
| índice de recursos | 1,7 s |
| parse do `startmenu2.gfx` | 0,5 s |
| desenho (rasterização) | ~5 s |
| **decodificação DDS + digest** | **~60 s** |

O gargalo não era o rasterizador: 60 s de 67 s eram DDS. Duas causas: o
`ImageLoader` paginava cada atlas **duas vezes** (`read_dds_bytes` já decodifica
para o digest e o chamador decodificava de novo) e o digest FNV-1a64 em Python
percorria cada pixel (8 s).

Correções: `read_dds_bytes(..., digest=False)` pula decodificação+digest para
quem decodifica por conta própria, e `ImageLoader` mantém cache em disco das
páginas já decodificadas (`native/build/scratch/dds_cache`, ignorado pelo git).

Resultado: **45 s → 24 s** (primeira execução) e **9,4 s** com cache de
texturas; a saída PNG é idêntica byte a byte.

Nota: isto é o oráculo/ferramenta de validação, não o runtime. O caminho de
execução é C++; qualquer requisito de desempenho pertence a ele.

## 10. O primeiro shell jogável (`dao-game`)

O menu já era desenhado corretamente por `native/tools/menu_shell.py`, mas apenas
como um quadro estático produzido por uma ferramenta Python. Para **jogar** falta
um aplicativo: uma janela que mostra o menu, aceita teclado e entra no mundo.

Foi adotado um **bake** explícito (decisão registrada): o runtime ainda não tem
interpretador Scaleform, então `native/tools/bake_menu.py` desenha o quadro com o
próprio `menu_shell.py` e grava três arquivos que o C++ carrega sem GFx:

```
<prefixo>.png    quadro legível, para inspeção humana
<prefixo>.rgba   RGBA8 no tamanho do palco (1024x768)
<prefixo>.rows   estágio + uma linha por botão: clipe|texto|x|y|w|h
<prefixo>.json   o mesmo, em JSON, para ferramentas
```

As linhas **não** são detectadas nos pixels: a primeira tentativa fez isso e
falhou — o logo e o campo de batalha são tão claros quanto o texto dourado, e o
`LoadGameButton` (esmaecido) caía abaixo de qualquer limiar que preservasse os
demais. As posições vêm do próprio filme: caminhada na lista de exibição com
composição de matrizes até o quadro raiz do perfil, registrando os clipes
nomeados.

Medido em `startmenu2.gfx` (quadro raiz 40): os seis botões ficam em x = 604 e
y = 388 (`NewGameButton`), 422 (`LoadGameButton`), 490
(`DownloadableContentButton`), 558 (`OptionsButton`), 592 (`CreditsButton`) e
626 (`QuitButton`, em twips/20). `ResumeButton` (y = 354) não aparece porque o
perfil o esconde sem save.

O runtime é `native/tools/dao-game.cpp`:

```
dao-game <root> --menu native/build/menu/title [--area <nome>] [--shot out.bmp] [--frames N]
```

- desenha o quadro do menu numa textura SDL e compõe a marca de foco **na CPU**
  (para `--shot` registrar exatamente o que a janela mostra, inclusive no driver
  `dummy`);
- ↑/↓ (ou W/S) movem o foco, Enter ativa, Esc sai;
- **New Game** inicia `dao-area-view --area <nome> --interactive` na mesma tela
  (área padrão `bhn100ar_castle_cousland`, a origem Nobre Humano — as duas áreas
  de origem medidas carregam: 57 criaturas em Castle Cousland, 5 na Harrowing
  `bhm500ar_tower_harrowing`); `Quit` fecha a janela; `Load Game` avisa que ainda
  não existe save; as demais dizem que não estão ligadas.
- `--dry-run` imprime o comando que New Game executaria e `--activate` injeta um
  Enter — assim o caminho menu → área é verificável sem janela.

Verificação: `SDL_VIDEODRIVER=dummy` + `--frames 2 --shot native/build/scratch/game_menu.bmp`
produz o título com a marca dourada à esquerda de *New Game*; `--activate --dry-run`
imprime `dao-area-view … --area bhn100ar_castle_cousland --interactive`. A janela
real usa o driver que o SDL escolher (aqui, `wayland`); a verificação headless
existe para não depender de sessão gráfica.

## 11. Texto no runtime: fonte própria (`dao/ui/font5x7.hpp`)

O jogo desenha texto com glifos **dentro** das películas Scaleform, que este port não
executa. Até aqui o runtime não escrevia uma única letra — o menu só mostrava texto
porque o quadro vinha assado do `menu_shell.py`, e a escolha de origem se comunicava
com quadrados e título de janela.

Agora existe uma fonte 5x7 do próprio projeto (`native/include/dao/ui/font5x7.hpp`):
tabela de glifos, avanço de 6 colunas, `draw_text` opaco e `draw_text_blended`
(alpha sobre a cena). Cobre `A-Z`, `0-9`, espaço e a pontuação que o HUD usa;
minúsculas dobram para maiúsculas.

Uso hoje:

- `dao-area-view`: HUD com área, modo (FLY/WALK), quadro, posição do olho, posição do
  jogador, distância viajada e bloqueios, mais a linha de controles no rodapé. Sai
  tanto no `--offscreen` (MODE STILL) quanto na janela interativa, e entra **antes** do
  empacotamento da textura, então o que se vê na janela é o que sai no BMP.
- `dao-game`: a escolha de origem deixou de ser seis quadrados e passou a listar
  `1 HUMAN NOBLE bhn100ar_castle_cousland` … com a escolha em dourado e o resto em
  cinza.

Detalhe que custou uma iteração: `Surface::rgba` é **top-down** (o `write_bmp` inverte
ao gravar, porque BMP é bottom-up); o primeiro HUD saiu com a linha dourada no rodapé.

Teste `dao-font-tests` (ctest) fixa o essencial de uma fonte escrita à mão: glifo
acende exatamente os bits da tabela, minúsculas dobram, avanço escala com o tamanho,
texto clipado não escreve fora da imagem e caractere desconhecido avança em vez de
travar.
