# Fase 36 — Geometria de nível (RML / `core/env`)

Objetivo: desenhar o *cenário* de uma área (paredes, terreno, água, árvores), o
que faltava para a cena deixar de ser atores flutuando no vazio.

## Onde a geometria mora

- O layout de geometria de um ambiente fica em
  `packages/core/env/<env>/<env>.rim` (base) ou
  `Addins/<addin>/core/env/<env>/<env>.rim` (DLC). Exemplo medido:
  `Addins/dao_prc_cp_1/core/env/kcc000d/kcc000d.rim`.
- O container guarda um `.rml` por sala, com nomes `<env>_<x>_<y>_<z>.rml`
  (`kcc000d_10_10_0.rml`) mais o layout raiz `<env>.rml`.
  Medido: **359 `.rml`** em `kcc000d.rim`.
- Cada `RML V4.0` (GFF4) lista modelos colocados: `file` (base da malha),
  `position`, `orientation`, `scale`, além de `bounds_center`/`bounds_radius`.
  A malha é `<file>.mmh`.
- `kcc000d.rml` (raiz) medido: **41 modelos**, `position (0,0,0)`, escala 1.0;
  exemplos: `kcc000d_water_10325`, `prp_treeline1_1` (com `name`
  `prp_treeline1_0`).

Convenção de eixos usada no tool: `y_up_to_z_up() * placement`, a mesma que
resolveu a orientação dos atores na fase 34. O modelo é escalado por `scale`
(1.0 na esmagadora maioria).

## Ferramenta

`native/tools/dao-room-view.cpp` → binário `dao-room-view`:

```
dao-room-view "<root>" --env kcc000d --offscreen out.bmp --width 1200 --height 800
```

- Descobre os containers do ambiente pelo índice de recursos (nomes `.rml` com
  prefixo `<env>`), lê cada layout, resolve cada modelo e acumula tudo num único
  mesh para o backend de software (luz por normal, sem textura por enquanto).
- `--limit N` limita o número de modelos colocados (útil para depurar).
- Câmera: enquadra a AABB de toda a geometria (`1.1 × extensão`), yaw 0.6,
  pitch -0.5.
- Guarda: modelos com mais de 200 mil vértices são descartados (cabeçalho de
  chunk corrompido não deve virar alocação absurda).

## Medições

`kcc000d` (DLC, ambiente com terreno, água e árvores):

| métrica | valor |
| --- | --- |
| salas (`.rml`) | 359 |
| modelos colocados | 2.866 |
| modelos sem malha | 33 |
| vértices acumulados | 4.516.214 |
| tempo total (índice + parse + raster 1200×800) | 5,07 s |

Verificação visual: o quadro mostra massas de terreno rochoso, faixas e pedaços
de malha coerentes (não ruído), ainda **sem textura** e sem recorte por frustum.

## O elo que faltava: `Layout` no `.are`

O `.are` (GFF3) **não** tem `RoomList`; ele tem um único campo **`Layout`** com o
resref do ambiente. Para `urn200ar_ruined_temple`: `Layout = 'lak401d'`, e
`packages/core/env/lak401d/` existe (com `lak401d.arl`, `.opf` e o `.rim`).
Ou seja, a área do templo **usa o ambiente `lak401d`** — o nome do ambiente não
tem relação com o nome da área.

Com isso, `dao-area-view --rooms` resolve o cenário sozinho: lê `Layout` do
`.are`, coleta os `<env>_*.rml`, monta a geometria e desenha no mesmo buffer dos
creatures/props, com os materiais/diffuse do caminho normal.

Medido (`urn200ar_ruined_temple --rooms --limit 3`, 1000×700): **30 salas,
2.765 modelos, 212 malhas únicas, 2.553 reaproveitadas, 32 sem malha, 1,87 s**
(antes do cache de geometria: 12,4 s — o mesmo mesh era re-parseado uma vez por
colocação); o quadro sai como vista aérea das ruínas
do templo (pedra/texturas corretas), personagens pequenos demais na escala da
área. Enquadramento automático com `--rooms` passa a usar o centro e a extensão
da cena inteira (`1.6 × extensão`), em vez do ator mais próximo — antes a câmera
ficava dentro de uma parede e o quadro virava ruído.

## Achado negativo (histórico): a área do templo não tem geometria nos pacotes indexados

`urn200ar_ruined_temple` (o templo das cinzas) tem `.are` no módulo
(`al_urn200ar_ruined_temple.rim`) mas **nenhum `.rml`/`.arl`**:

- `packages/core/env` tem 448 entradas e **nenhuma** começa com `urn`;
- o índice inteiro tem **0** `.arl` e **nenhum** `.rml` com prefixo `urn`;
- o `RoomList` não existe no `.are` lido (GFF3), então nem há lista de salas.

Conclusão registrada: para essa área a geometria não vem de `core/env`; ou usa
um ambiente compartilhado com outro nome, ou está num pacote que o índice não
cobre. Não é bloqueio do leitor — é preciso descobrir o nome do ambiente.

## Clip de plano próximo (o "vidro quebrado")

Vistas de dentro do cenário saíam como estilhaços: triângulos que **atravessam**
o plano da câmera projetam-se invertidos e pintam uma cunha na tela inteira. O
rasterizador de software não recortava nada. Agora `SoftwareBackend::rasterise`
recorta o triângulo contra `w > 1e-3` (Sutherland-Hodgman no plano próximo,
interpolando `x/y/w/u/v/light`) e triangulariza o polígono resultante em
`rasterise_triangle`. Depois disso o interior passa a mostrar paredes de pedra,
arcos e texturas em vez de ruído.

Também foi adicionada a câmera `--eye` (fica na posição do ator alvo, um pouco
acima do centro, olhando para onde ele está virado — yaw vem do quaternion do
`.are`), para olhar o nível por dentro em vez da vista aérea.

Observado ainda: nesse ponto (`lak401d`, `urn200ar_ruined_temple`) o quadro por
dentro mostra paredes/arcos e **vazio no chão** — falta descobrir onde o piso é
colocado (provavelmente outras salas/`.rml` ou um modelo de piso separado), e o
`DAO_CULL` ainda é experimental (os dois sinais de winding não foram
classificados como "certo").

## Os arquivos `*_ll` e `*_lc` não são geometria

Cada sala também aparece no RML como `<resref>_ll` (e uma como `_lc`). Esses
`.mmh` **não têm `mesh_name` e têm 0 sub-meshes** — são stubs de layout/LOD, não
malhas. Medido: `lak401d_0_ll`, `lak401d_8_ll`, `lak401d_13885_lc` todos com
`mesh_name=''`, `submeshes=0`. O loader agora tenta o nome literal primeiro
(`<file>.mmh`) e só depois a variante `_0`; os stubs continuam sendo pulados
porque não têm geometria.

## Piso: os dados dizem o que existe, e não há piso embaixo daquele ator

Verificação com os dados (não com a imagem):

- Pisos existem como **props**: 103 instâncias (`TVI_Floor_01_0`,
  `Tvi_DomeFloor_*`, `prp_rockfloor0{1,2,3}_0`) nas 30 salas.
- Para o ator em `(0.53, -11.00, -3.83)` (genitivi), o piso mais próximo está a
  **27,3 m** (`Tvi_DomeFloor_1_0`, sala `lak401d_8`), e **nenhum** modelo com
  `bounds_center`/`bounds_radius` cobre a coluna do ator — o único que cobre é o
  stub `lak401d_13885_lc` (raio 294, sem geometria).

Ou seja: naquele ponto o RML realmente não coloca piso. Antes de chamar isso de
defeito do renderer é preciso decidir qual é a fonte do chão ali — collision
(`.opf`/`.phy`) ou um `blk_*` sem metadados de bounds. Registrado como aberto.

## Culling por distância (`--room-radius`)

O nível inteiro tem 2.765 modelos; só os que estão perto do ponto de vista
importam. `--room-radius R` mantém apenas modelos cujo
`bounds_center`/`bounds_radius` (mais a posição da sala) está a `R + raio` do
primeiro creature colocado:

| recorte | modelos | únicos | tempo (900×650) |
| --- | --- | --- | --- |
| sem culling | 2.765 | 212 | 1,87 s |
| `--room-radius 25` | 40 | 17 | ~1,07 s |
| `--room-radius 30` | 48 | 18 | ~1,1 s |

Continua sendo culling **por distância**, não por frustum: não usa a câmera.
Efeito colateral registrado: com o recorte ligado e a câmera em modo
"área inteira", o enquadramento passa a usar só a geometria que sobrou, então o
quadro vira um patch pequeno no vazio — o recorte é para a vista de perto
(`--eye`/`--distance`), não para a vista aérea.

## Primeiro viewer controlável (`--interactive`)

`dao-area-view --interactive` abre uma janela SDL2 e deixa **andar de verdade**:

- `W`/`S` frente/trás, `A`/`D` lateral, `←`/`→` gira a câmera, `↑`/`↓` inclina,
  `Esc` sai.
- Movimento a 1,6 m/s, aceito só quando a célula de destino é caminhável no nav
  grid (`nav_grid::is_walkable`); passos recusados são contados.
- Câmera em terceira pessoa a 6 m, alvo 1,5 m acima dos pés; conversão
  área→render `(x, y, z) → (x, z, −y)`.
- `--frames N` (loop finito) e `--auto-forward` existem para testar sem display:
  com `SDL_VIDEODRIVER=dummy` a verificação passou (60 quadros, 0,29 m andados,
  posição final `(0.69, −10.76)`), e `--offscreen` grava o último quadro.

Limite medido: com o backend **software** e `--room-radius 120` o quadro custa
centenas de ms (grade completa ≈ 1,5–2 s), então isso serve para validar a
lógica, não para jogar. Para uso real falta **swapchain Vulkan** (hoje o backend
Vulkan é só offscreen).

O quadro interno perto de `(0.53, −11.0, −3.83)` mostra um ator, esqueletos e
patches de neve **sem piso contínuo**. Investigado (ver "Sem piso no pátio"
abaixo): não é bug de carregamento — o dado não tem esse piso.

## Backend Vulkan no viewer (`--backend vulkan`)

`dao-area-view` aceita `--backend vulkan` e usa `create_vulkan_backend()`
(offscreen; o resultado é resolvido e apresentado pelo chamador).

**A "divergência Vulkan" era bug do rasterizador software.** Mediado por lote:

| lote | antes | depois | causa |
| --- | --- | --- | --- |
| `tvi_master` | 44,8% | 0,4% | software não aplicava luz no caminho texturizado |
| `snowpack` | 21,1% | 0,1% | idem |
| `trashpile` | 0,0% | 0,0% | — |
| quadro completo | 54,6% | **0,3%** | idem |

O ramo texturizado do software (que existe desde a tint de cabelo/pele)
multiplicava a textura pelo `tint` e **esquecia o `light`**, enquanto o shader
fazia `base * in_light`. O sintoma parecia geometria faltando porque pixels mais
escuros caíam abaixo do limiar usado para contar "lit".

Diagnósticos que ficaram no caminho e que agora servem para o futuro:

- teste sintético de **64 draws** com texturas 256²: diferença 0 → não é limite de
  draws, descritores nem tamanho de textura;
- `DAO_UNLIT=1` separou sombreamento de geometria (foi o que achou o bug);
- plano distante (`DAO_FAR`) descartado; dois quads coplanares empatam igual nos
  dois backends (z-fighting descartado).

Resíduo de 0,3%: `alpha_test` (só o software descarta alfa) e `tint` por material
(o Vulkan ignora `item.tint`, usa só `item.colour`).

### Marcadores de objetos sem geometria (`--markers`)

O `ARE` lista seis tipos de objeto; criaturas e placeables têm modelo, os outros
quatro não. `--markers` desenha um octaedro por waypoint (azul), emissor de som
(verde), trigger (vermelho) e stage (amarelo), sem entrar no enquadramento
automático.

Contagens no templo batem com o oráculo: `waypoint 14, sound 49, trigger 60,
stage 4` (oráculo: 14/49/60/4, além de 79 criaturas e 64 placeables). No corpus
inteiro: 303 áreas com 8.760 criaturas, 7.299 placeables, 6.076 waypoints, 5.442
sons, 4.366 triggers e 1.250 stages.

Os marcadores usam um lote por cor com `unlit` explícito, senão a iluminação
escurece a cor de depuração; software×Vulkan nesse caminho fica em **0,02 %** de
pixels diferentes, com a mesma contagem de pixels de marcador nos dois backends.

### Física: campos semânticos das formas (oráculo × runtime)

`PhyShape` passou a expor material físico (6059), grupo de colisão (6245), máscara
de colisão (10 campos de byte + as duas derivações do engine), `allowEmitterSpawn`
(6244), `fadeable` (6252), e `PhyScene.volume` (6237); o **nome** passou a vir de
6241 (`CollisionBox03`) e 6059 ficou como material — antes o leitor usava 6059 como
nome.

Bits da máscara, medidos em 40 `.phy` de área (`lak`/`kcc`/`dfi`) contra 40 de
personagem (`c_`/`uh_`/`hm_`): geometria de nível traz **0x20 ou 0x10000** (máscaras
`0x82002020`, `0x80010000`), personagens trazem **0x2** (`0x81000002`), e o **grupo
é 0 em todos**. Nas duas áreas medidas (`lak401d`, `kcc000d`, 170 arquivos) a regra
separa 84 formas estáticas de 1 não estática.

Convenção conferida por extensão do soup em `lak401d`: `x −74,6..116,0`,
`y −30,9..248,0`, `z −10,3..41,2` — `z` é a altura, então a consulta está no eixo
certo. A casca do nível não contribui colisão: os 31 `lak401d_*.phy` (`_ll`, `_lc`)
são GFF4 PHY válidos com **0 formas**; os 19.466 triângulos vêm dos modelos
posicionados (tiles e props).

### Andar sobre colisão, não sobre o nav grid

`dao-area-view` monta um `CollisionSoup` em espaço de mundo com os `.phy` dos
**modelos posicionados** (não a casca, que não tem formas) e uma `WalkGate` decide
o passo: existe piso no destino e a diferença de altura é ≤ **0,45 m** (um degrau);
o pé segue `height_at`, então rampa sobe a câmera. Sem soup, cai no nav grid — o
comportamento antigo.

A composição é a do oráculo (`pose_from` + `compose` da sala e do modelo, mais a
pose própria de cada forma), **não** a matriz de render: `tile_shrink` e o
`stacked_offset` são remendos de desenho e não entram na colisão.

Paridade com o oráculo em `lak401d` (`--no-static`, só `.phy`): **9.877 triângulos
nos dois lados** e as mesmas alturas — `(-11.52, 16.40)` → **1,2559571577512898**
nativo `1.256`, e os outros quatro pontos "sem apoio" nos dois. Sem `--no-static`
o oráculo tem 19.466 triângulos porque soma o **`.opf` estático**, que o nativo
ainda não lê: as superfícies em 24,69/24,33 vêm dali.

O **`.opf` estático** agora entra no soup nativo via `parse_collision_scene` +
`build_triangle_soup` (que já existiam e já tinham paridade própria): 9.589
triângulos, somando **19.466** com os modelos — o número exato do oráculo. Ele
**não está no índice de recursos**: os `.opf` são soltos no disco (8,3 MB em
`packages/core/env/lak401d.opf`), como os áudios, então o viewer cai para o caminho
solto quando o índice não lista o nome.

Teste headless do caminhar (`--at -11.52 16.40 1.256 --walk-test 60`): 36 passos
andados, 24 recusados, fim em `y = 12.80` com piso 1,360 — a borda da ilha de
colisão, não uma célula de nav grid.

### Correção: o nav grid é a fonte de caminhabilidade, não a colisão

O `--walk-test` virou um leque de 16 rumos com **os dois portões lado a lado**, e
o resultado desfez a conclusão anterior. Do spawn do templo (`0.533, -10.996`,
piso −4.045), 200 passos de 0,1 m:

```
headings 0..15  collision 0.50–6.00 m   nav 2.00–20.00 m
```

Com só a colisão o jogador fica numa **ilha de 6 m**: 14 dos 16 rumos param num
**buraco** (sem superfície), não numa parede. O nav grid abre 20 m em dois rumos
onde a colisão para em 0,5 m. Ou seja: a geometria `.phy`/`.opf` cobre 19.466
triângulos num terreno de 190 × 279 m — é esparsa por natureza, e o motor de 2009
anda no **grid pré-computado do ARL**, usando a colisão para física e altura.

Depois de inverter o portão (`nav` decide, colisão só veta degrau > 0,45 m e dá a
altura, buraco = altura desconhecida e não parede), os dois coincidem em 13 dos 16
rumos; a colisão veta **um** (90°, 13,80 m contra 20,00 m do nav — um degrau real) e
o rumo 270° fica totalmente aberto (20 m, piso descendo de −4.04 para −10.14).

Teste de paridade à parte: em 9 pontos da grade de alturas, nativo × oráculo batem
(`24.690` × `24.68977297655432`, `1.256` × `1.2559571577512898`, seis "sem apoio"
nos dois) e o total de triângulos é o mesmo (19.466).

### Busca de caminho (A*) e o que andar de verdade revelou

`find_path` existe agora nos dois lados: A* de 8 vizinhos com **custos inteiros**
(1000 reto, 1414 diagonal), ordem de expansão fixa e proibição de cortar quina. Os
custos são inteiros de propósito — caminhos de custo igual precisam resolver nas
mesmas células em C++ e Python, e custo em ponto flutuante faria o desempate
depender de arredondamento. `tests/test_nav_path.py` (5 casos) e
`native/tests/nav_path_tests.cpp` fixam **os mesmos digests** (`3ec7b5cbec5a687e`,
`ef02bba37673068b`, `fb6f1fc6bd05f058`); se as implementações divergirem, uma das
duas suítes cai. O oráculo roda em grids sintéticos porque o leitor de ARL do Python
pula as listas `NAVI` em massa de propósito (nunca carregar 242 mil células).

Andar um caminho real (`--path`) achou três defeitos que nenhuma paridade mostraria:

1. **O teto era lido como piso.** `height_at` devolve a superfície *mais alta* sob o
   ponto; em `(0.42, 2.72)` o piso está em 0.018 e o telhado em **19.133**, então o
   portão via um degrau de 19 m e recusava tudo. Agora a consulta leva um teto de
   `altura_dos_pés + 0,45`.
2. **Seguir a altura subia no telhado.** O mesmo problema, um passo adiante: a
   posição vertical passou a só aceitar superfície dentro de um degrau da altura
   atual.
3. **Recalcular o nav a cada 10 cm recusava caminho legal.** Interpolar entre dois
   centros de célula na diagonal passa pelo canto compartilhado, que pode cair numa
   célula bloqueada; seguir caminho agora usa só a metade de colisão
   (`step_ok`), porque a rota já foi validada célula a célula.

Resultado no templo, do spawn `(0.533, -10.996)`:

```
183 células, custo 184070, digest 046f5e0cb1b01c57 -> andou 91.97 m, 0 recusas
103 células, custo 102000, digest 14c0a0659470b6ea -> andou 50.93 m, 0 recusas
```

Piso ao longo dos dois caminhos: −4,04 a −3,97 (plano; a colisão só cobre trechos).

A rota também é testada contra os **gatilhos do cenário** (`TriggerList`): os 60 do
templo, com raio de 1,5 m (a largura de um vão de porta). Dos 60, a rota de 91,97 m
cruza **2**: `urn200tr_genitivi_intro` em `(0.26, -4.40, -1.52)` no passo 70 (0,16 m
da rota) e um gatilho **sem tag** em `(0.09, 26.49, 0.50)` no passo 403 (0,33 m).
O primeiro é a cena de abertura do templo — o caminho que o jogador anda aciona o
início da área, que é o elo entre movimento e transição de área.

### O gatilho não carrega script: ele aponta para um template

A linha do `TriggerList` no `.are` **não tem campo de script**. Os campos dela são
`TemplateResRef`, posição, orientação, `Active`, `Geometry`, `Importance`,
`VarTable`, `Tag` (e, nalguns, `Type`, `ReverbPreset`, `SoundList`). O script vem do
**template `.utt`**:

```
urn200tr_genitivi_intro.utt -> EventScript gen00tr_talk
gen00tr_talk.ncs  9106 bytes  digest d22f2cb56276cb32  (packages/core/data/designerscripts.rim)
```

O digest do `.ncs` bate com o FNV-1a 64 calculado no oráculo Python sobre os mesmos
9.106 bytes — o caminho canalizado (ARE → `.utt` → `.ncs`) está verificado dos dois
lados.

### O script do gatilho, decodificado

`gen00tr_talk.ncs` agora é lido por inteiro: **1.363 instruções**, 56 rotinas de
motor distintas, digest `bbbcd842c51c2b03`. A tabela de opcodes, os códigos de tipo
(0 nenhum, 1 direto, 3 int, 4 float, 5 string, 6 objeto, 96 recurso) e os tamanhos
de operando vieram de fatos do xoreos (GPLv3, registrado em `THIRD_PARTY.md`), mas o
layout do `action` **não**: o xoreos lê argumentos embutidos, e essa leitura
desalinha a varredura em offset 165. Nos scripts pequenos do jogo
(`merchant_core`, `zz_upgrade`, `zz_test_restriction`, `fillstamina`, `georg`) o
`action` cai sempre em 5 bytes e a instrução seguinte é o `retn` final; com 5 bytes,
**253/253 scripts do `designerscripts.rim` andam até o comprimento declarado**.

As strings do gatilho dizem o que ele faz: `TRIG_TALK_SPEAKER`, `TRIG_TALK_REPEAT`,
`TRIG_TALK_DIALOG_OVERRIDE`, `TRIG_TALK_SET_PLOT`, `TRIG_TALK_SET_FLAG`,
`TRIG_TALK_SET_PLOT2` — é o gatilho de conversa do Genitivi, não uma cena: o
"intro" no nome se refere à conversa de entrada, e o script lê variáveis locais do
objeto para decidir se fala, repete ou abre um diálogo específico.

### Os números viraram nomes: `script.ldf`

O próprio jogo traz a tabela: `script.ldf` (306.005 bytes, dentro de
`packages/core/patch/patch003.erf`, "(c) BioWare Corp, 2007", "The list of actions
and pre-defined constants") declara cada ação no formato que o compilador vê —
`int GetLocalInt( object oObject, string sVarName ) = 63;`. São **653 ações**
declaradas, e o `= <id>` é exatamente o id que a instrução `action` guarda.

Com isso o script do gatilho fica legível: 56 rotinas distintas, **55 declaradas**,
uma não (`504`). As mais chamadas:

```
11x int GetLocalInt(object, string)          7x string GetLocalString(object, string)
 5x int IsFollower(object)                   5x object GetHero()
 5x string ToString(any)                     4x string GetTag(object)
 4x int GetObjectActive(object)              4x void SendGameEventRunDatabase(...)
 4x object GetModule()                       3x int IsObjectValid(object)
```

Ou seja: o gatilho lê variáveis locais do objeto, checa se quem pisou é seguidor /
o herói, e dispara um evento pelo banco de eventos
(`SendGameEventRunDatabase`) — é um gatilho de conversa dirigido por variáveis, não
uma cena.

### O gatilho, lido: variáveis, leituras e a escrita

Cruzando `urn200tr_genitivi_intro`, o que o objeto responde não vem do `.are` — a
`VarTable` da linha está **vazia**. Vem do template `.utt`, **17 variáveis**:

```
TRIG_TALK_SPEAKER          3 = urn110cr_genitivi
TRIG_TALK_REPEAT           1 = 0
TRIG_TALK_DIALOG_OVERRIDE 12 = NONE
TRIG_TALK_ACTIVE_FOR_PLOT  3 = 8CE4023E92AE438DABFA2CDAB9A8290E
TRIG_TALK_ACTIVE_FOR_FLAG  1 = 12
TRIG_TALK_NO_TALK_IF_STEALTH 1 = 0
```

O script lê 18 variáveis locais nessa ordem — começando pelo falante e pelo gate de
plot — e escreve **uma**: `CREATURE_RULES_FLAG0` (que o objeto não declara). Quatro
das leituras são de nomes ausentes no template, logo respondem o padrão tipado (0),
o que já é comportamento: o script está preparado para objeto sem essas variáveis.

O leitor de argumentos é **heurística de proximidade** (a constante empilhada antes
da chamada), não uma máquina virtual: ele diz o que é lido e com que valor, e não
decide ramificação nenhuma. Duas chamadas (offsets 5986 e 6161) ficam sem nome
porque nenhuma string as precede no trecho linear — registrado como tal, não
inventado.

### Executar em vez de ler: a VM de pilha

`script_vm.py` executa o subconjunto que o dado prova: pilha tipada, aritmética,
comparações, lógica, shifts, saltos (`jmp`/`jz`/`jnz`/`jsr`/`retn`), `rsadd`, as
movimentações de frame (`cptopsp`/`cpdownsp`/`movsp`/`cpdownbp`) e uma pilha de base
pointer (`savebp`/`restorebp`/`incbp`/`decbp`). Dois detalhes custaram correções:
`cpdownsp`/`cptopsp` contam **bytes** (palavra = 4 bytes), não slots; e o `const`
tem o tipo em `+1` e o valor em `+2`.

De funções de motor, só duas: `GetLocalInt`/`GetLocalString`, cujo comportamento as
tabelas de variáveis demostram (ausente → padrão tipado). Qualquer outra levanta
`UnimplementedRoutine` com o id, e o relatório diz onde parou.

O contexto de evento veio do próprio dado: `script.ldf` declara
**`EVENT_TYPE_ENTER = 8`** (473 constantes, 116 `EVENT_TYPE_*`), então o gatilho
entrega um evento com `type_id = 8` e criador = o objeto do gatilho.

Rodando o script do Genitivi com as 17 variáveis do template e esse evento:
**140 instruções** e a **primeira decisão real de jogo** —
`GetEventType(ev) == EVENT_TYPE_ENTER` → `8 == 8`, verdadeiro. Para em
**`IsModalAbilityActive` (id 726)**, que precisa de estado vivo da criatura: é o
limite honesto de hoje.

Depois disso entraram as consultas de objeto (`GetTag` 209, `GetObjectType` 207,
`IsObjectValid` 206, `GetObjectActive` 141) sobre um `ObjectState` (tag, tipo, ativo,
variáveis), com os tipos vindo de `script.ldf` (trigger 128, creature 32, placeable
512, area 8). Elas **não moveram a fronteira**: o script segue parando na instrução
140, em `IsModalAbilityActive` (726), que pergunta por habilidades modais de uma
criatura — estado que o runtime ainda não tem. Registrar isso é melhor que responder
zero e fingir que a decisão foi tomada.

**A pilha estava modelada errado**, e isso custou três iterações. O motor pré-aloca
slots e move um ponteiro: `cpdownsp` escreve o slot **sem liberar** a origem, e
`movsp` (operando em **bytes**, `-4` = um slot) é quem libera. Modelada como lista
que apaga na cópia, o evento era sobrescrito por um zero reservado e o guarda nunca
via o evento. Agora há `sp` explícito, `_push`/`_pop`, e `cpdownsp` **falha** em
destino fora da pilha viva em vez de pular a escrita em silêncio — foi esse silêncio
que escondeu o defeito.

### Varredura do corpus de scripts

`packages/` tem 2.884 `.ncs` no índice: **2.744 andam até o comprimento declarado** e
**140 falham**, todos com `bad NCS signature` em payloads de `Addins/`
(`08 5a 34 27 …`) — os DLC V2.2 protegidos, que a política mantém opacos. Nenhuma
falha de leitura fora desses.

O opcode `0x2E` não existe na tabela do xoreos (`OPCODE0`); medi-lo pela regra do
"tem de cair exatamente no fim declarado" dá **2 bytes** (opcode + tipo), o único
tamanho consistente — é o mesmo método que resolveu o `action` de 5 bytes.

### A tabela de ações tem lacuna, e os patches se contradizem

Quatro cópias de `script.ldf`: base **651** ações, patch001 **653**, patch002 **657**,
patch003 **653**. O patch003 não é superset do patch002 — perdem-se 443
`GetConversationEntryParameter`, 860 `RequestTarget`, 861 `SetPlotActionCooldown`,
862 `IsPackageLoaded`. Por isso a resolução usa a **união** das quatro (657), e não
"o patch mais novo vence" (que é justamente o defeito de precedência já registrado
para o índice de recursos).

Mesmo com a união, **20 ids são chamados e não declarados em nenhuma cópia** (691
chamadas no total), com `712` em **268** chamadas, `673` em 113, `504` em 109,
`180` em 56. `cscript.ldf` não resolve: são 160 ações num espaço de ids próprio
(0..171). O `504` do script do Genitivi é um desses vinte, então o nome dele fica em
aberto por enquanto — o que se sabe é que o script o chama uma vez.

O segundo gatilho cruzado **não é de script**: não tem `TemplateResRef` nem `Tag`;
tem `Type = 4`, `ReverbPreset = "DA custom large chamber"` e `SoundList` — é uma
região de som/reverb. Ou seja, "gatilho cruzado" não implica transição de área, e
agora o dado diz qual é qual.

Isso vira `is_static_world()` em `collision_scene.py` — um filtro **opt-in**: o
significado oficial de cada bit não está decodificado, então a regra é uma
correlação medida, não uma verdade do formato, e nunca é aplicada em silêncio.

Paridade com uma coluna de digest semântico (`attrs_digest`) no scan dos dois lados:
**19.451 rótulos, `diff 0`** sobre o corpus inteiro, `Addins/` incluído. O caminho até
esse número está registrado porque cada etapa escondeu a seguinte: o leitor local do
harness não inflava payload comprimido de V2.0/V2.1; corrigido isso, o digest novo
estourava `AttributeError` em toda forma com grupo e um `except Exception` por entrada
engolia 6.688 arquivos sem log; corrigidos os dois, o scan fechou em 19.451.

### Shader: alpha cutout e tint no caminho GPU

O fragment shader só amostrava a textura e multiplicava pela luz: `alpha_test`,
`tint` e `tint_luminance` do `DrawItem` existiam apenas no rasterizador de software.
O `push_constant` levava `flags` e `info` sem uso, então a correção usou campos que já
estavam no bloco (sem crescer os 112 bytes): `flags.w` = cutout, `info.xyz` = tint e
`info.w` = modo luminância (cabelo).

Resultado medido no templo, `DAO_VK_NEAREST=1` (filtragem igual nos dois lados):

```
1 criatura, 480x360:  0,02 % de pixels diferentes
5 criaturas (56.753 vértices, 72.812 triângulos): 0,09 %
```

O **blend por `tint_mask`** (pele pintada dentro do atlas da roupa) também passou
para o GPU: o set 1 ganhou um segundo sampler (binding 1) e o modo de sombreamento
vai empacotado em `info.w` (0 tint simples, 1 luminância, 2 máscara):

```
peso = textura(máscara).r
base = texel * (1 + (tint - 1) * peso)
```

Um detalhe que importava: o upload da máscara usa um `TextureSlot` **próprio** —
reaproveitar o slot do diffuse sobrescrevia os handles da imagem principal e
vazava a textura de diffuse.

Paridade depois disso, mesmo enquadramento:

```
1 ator: 0,02 %     5 atores (72.812 triângulos): 0,09 % → 0,03 %
```

Os números antigos de 0,3 % foram medidos noutro enquadramento, então não são
comparáveis linha a linha — o que dá para afirmar é que tint, cutout e máscara
existem agora nos dois backends e que a diferença restante é de arredondamento de
amostragem, não de caminho ausente.

### Cintilação do piso: causa encontrada (backface culling)

O usuário deu a posição da câmera e o material: `tvi_master | tvi_master` — o mesmo
material desenhado duas vezes no mesmo pixel (`DAO_ZFIGHT_DEBUG`). Investigando a
geometria no ponto:

- `Tvi_DomeFloor_1_0` vai de **z = 0,00 a 0,18**; `Tvi_DomeFloor_2_0` vai de
  **z = −0,20 a 0,00**, no mesmo lugar. Ou seja: a **face de baixo** de um piso e a
  **face de cima** do outro são exatamente coplanares em z = 0.
- O motor original descarta faces traseiras; nós não descartávamos nada, então as
  duas faces eram rasterizadas e disputavam o pixel.

Culling global foi testado e **revertido**: o nível mistura orientação entre assets
(piso e paredes discordam), então uma regra global apaga um dos grupos — o usuário
relatou "quase todo o piso sumiu". Culling agora é opt-in (`DAO_CULL=1|2`).

Correção que ficou: **modelos empilhados no mesmo XY recebem 1 mm de descida**
(`stacked_offset`), separando faces encostadas. Medido no ponto do usuário:
disputa cai de **1600 → 558** pixels. Combinar com `--tile-shrink 0.97` leva a 539;
os ~539 restantes são entre placements diferentes do mesmo material e ainda não
têm par identificado — o batch junta vários modelos, então a identidade se perde.

Registro do que foi tentado antes (tudo medido, tudo revertido): `backface culling`
global (resolve 1600→33 mas apaga o piso), reversed-Z, `GREATER_OR_EQUAL`,
`DAO_VK_DEPTHBIAS`, `--tile-shrink`.

Trecho antigo (mantido como histórico): **backface culling ligado por padrão** nos dois backends (software mantém
área de tela positiva; GPU usa `frontFace = CLOCKWISE` + `CULL_MODE_BACK`).
Medido no ponto do usuário: pixels em disputa caem de **1600 → 33**. Paridade
software×Vulkan com culling e amostragem nearest: **0,29%** de diferença.
`DAO_CULL=0` desliga (os testes unitários de rasterização usam isso).

### Cintilação de piso sobreposto (investigação anterior)

Sintoma relatado com `--present`: superfícies texturizadas cintilam ao andar, e
**desaparecem com `DAO_VK_NODEPTH=1`** — logo é disputa de profundidade, não
sombreamento. O usuário localizou como "dois pisos sobrepostos".

Medições feitas aqui:

- quadros **parados** na GPU são idênticos (0% de diferença em 4 capturas) → não é
  instabilidade temporal;
- girar 0,0005 rad muda 0,32% dos pixels, em manchas, não em silhuetas;
- reversed-Z e `GREATER_OR_EQUAL` **não** mudaram esse número (revertidos);
- a `.rml` lista **21 modelos duplicados** no mesmo arquivo/posição/orientação —
  agora descartados (`placed_once`), com aviso em `DAO_AREA_DEBUG`.

Correção opcional para superfícies quase coincidentes: `DAO_VK_DEPTHBIAS=1` aplica
um viés de profundidade monotônico por draw (`-1e-6 * (índice % 64)`, via
`VK_DYNAMIC_STATE_DEPTH_BIAS`), de modo que o último draw vence de forma
determinística em vez de por ruído de float.

### Filtragem de textura (mipmaps + anisotropia)

O sampler da GPU era `NEAREST` com `maxLod = 0` e uma única mip: superfícies
texturizadas "fervilhavam" ao mover a câmera. Agora:

- `upload_texture` gera a **cadeia de mips** por blit linear (imagem criada com
  `TRANSFER_SRC | TRANSFER_DST | SAMPLED`, `mipLevels = floor(log2(max(w,h))) + 1`);
- sampler padrão com `LINEAR`/`LINEAR`/`MIPMAP_MODE_LINEAR`, `maxLod` livre e
  **anisotropia** até 8 (limitada por `maxSamplerAnisotropy` do device).

`DAO_VK_NEAREST=1` volta ao modo exato (nearest, sem mips) que os testes de paridade
usam — `native/tests/vulkan_render_tests.cpp` liga esse modo no início. Medido:
quadro padrão vs `DAO_VK_NEAREST=1` difere em 15,3% dos pixels, ou seja a cadeia
de mips está de fato em uso.

### Swapchain e apresentação (`--present`)

`--present` cria uma janela Vulkan (SDL + `SDL_Vulkan_CreateSurface`) e o backend
apresenta direto na swapchain: o quadro é renderizado no alvo offscreen, copiado
por **blit** para a imagem adquirida e entregue ao presentation engine (`FIFO`,
vsync). O caminho antigo (readback + textura SDL) continua sendo o padrão.

Verificado com **Xvfb** (`:99`) e WSI X11: captura de tela mostra o quadro
renderizado dentro da janela, e 200 quadros a 640×480 levam ~2,55 s de parede
(incluindo ~1,5 s de montagem da cena) — ou seja ~5 ms/quadro sem vsync.

Ressalvas honestas:

- testado apenas em **X11/Xvfb**; no desktop Wayland do usuário o SDL usa WSI
  Wayland, que não foi exercitado aqui;
- `resolve()` retorna `Surface` vazia quando está apresentando (não há pixels para
  o chamador);
- resize da janela recria a swapchain apenas quando `vkAcquireNextImageKHR`
  devolve `VK_ERROR_OUT_OF_DATE_KHR`.

### Viewer interativo na GPU

`--interactive --backend vulkan` funciona: os quadros do Vulkan são resolvidos e
apresentados via textura SDL (sem swapchain). Custo por quadro a 480×360:
`begin 0,01 ms` + `resolve 2,46 ms` depois de **cachear os buffers de malha entre
quadros** — antes o `begin_frame` reenviava a geometria toda e custava ~5,8 ms.
O cache é indexado pelo endereço da `MeshData` + contagens de vértice/índice;
válido porque a animação passa por paletas, não por reescrever vértices.

A órbita da câmera estava com a base errada: a fórmula esférica ainda assumia
**Z-up** (`x/y` no plano, `z` como altura), enquanto o espaço de render é **Y-up**.
Resultado: seta esquerda/direita girava a câmera para **cima/baixo** (movimento em
elipse) em vez de orbitar o personagem. Corrigido: `eye = (t.x − d·cosP·sinY,
t.y + d·sinP, t.z + d·cosP·cosY)`; `DAO_UP_Z=1` mantém a variante antiga.
Verificado por medição (altura constante 13,258 em yaw 0/90/180/270) e por quadro
(medalhão do piso e colunas em pé). O pitch do modo interativo agora é limitado a
±1,35 rad.

### Câmera livre (`--fly`, tecla `F`)

Além de andar (WASD preso ao nav grid), agora existe câmera livre: `--fly` começa
nela e `F` alterna em tempo real. Controles: **W/S** para frente/trás na direção
do olhar, **A/D** strafe, **Q/E** desce/sobe no eixo do mundo, **Shift** acelera
(4×), **botão direito + mouse** gira (mouse relativo), setas continuam girando.

Giros agora vêm do **estado das teclas**, não do auto-repeat do SO: antes a
rotação só avançava a cada evento repetido, então apertar qualquer outra tecla
roubava o repeat e a câmera parava. `D` e `F` liam a variável errada (`down`, que
é o flag de descida do Q), o que deixava D inoperante e F morto; corrigido para
`down_state`. O sinal do yaw foi invertido para "seta esquerda gira para a
esquerda" (forward é `(sin yaw, cos yaw)`), o vetor de strafe virou
`(cos yaw, 0, sin yaw)` e o mouse passou a somar em vez de subtrair.

Teclas de movimento agora também vêm de `SDL_GetKeyboardState` (por **scancode**),
não só de eventos: no Wayland do usuário o SDL não resolve keysym de letras
(setas e teclado numérico chegam, letras e espaço não), e o polling mantém WASD/QE
funcionando nesse caso. `Tab` alterna fly/walk como atalho independente de layout
(as letras podem não chegar). Se o teclado continuar mudo, `SDL_VIDEODRIVER=x11`
resolve — verificado com Xvfb: no driver x11 as letras chegam normalmente.

Verificado sem janela (driver dummy): partindo de `(-7,61, 14,76, -64,19)` com
`--auto-forward`, após 600 quadros a câmera está em `(-3,95, 12,39, -69,54)` —
deslocamento paralelo ao vetor de visão `(cosP·sinY, −sinP, −cosP·cosY)` e com
componente vertical negativa, como esperado para pitch 0,35.

A câmera do modo interativo agora respeita `--distance` (antes ficava fixa em 6 m
e entrava nas paredes).

Observação de dado: a partir do spawn do genitivi a vista é o ator + ossos sobre
fundo vazio — é a lacuna já registrada (a `.rml` da sala 0 não tem piso/estrutura
nesse ponto).

## Sem piso no pátio (verificado, não é bug nosso)

Ponto do genitivi `(0.53, −11.0, −3.83)`:

- **42 modelos** de todas as `.rml` têm bounds que contêm o ponto — e **todos**
  vêm de `lak401d_0.rml`, que tem só **76 modelos**: `prp_snow*`, `prp_icicle*`,
  `TVI_Smstair_01_0`, `blk_05_0`, `fxe_swampcloud_p`.
- `lak401d_0_ll` (o "shell" do nível) **não tem malha**: GFF4 com `6000` nome,
  `6005` vazio, `6306` lista de filhos vazia, escalas 0. Ou seja, o shell é um
  marcador vazio, não geometria.
- Com o filtro de interior desligado a vista enche de **neve** (o chão do pátio é
  feito de `prp_snow*`), e mesmo assim não forma superfície contínua.

Conclusão: o piso do pátio **não está nas `rml`** (nem em modelo grande de outra
sala — a varredura por bounds cobre todas as 30). O que existe ali é neve/gelo e
adereços. Ou o terreno vem de outro sistema (heightmap/terrain ainda não
decodificado), ou a sala 0 é só decoração sobre um piso que o jogo monta por
outro caminho. Fica registrado como **lacuna de dado**, não como defeito de
carregamento — e é por isso que `--interior` piora justamente essa vista.

## Câmera livre (`--at`) e o problema aberto do enquadramento de perto

Foi adicionado `--at x y z` (ponto de vista explícito, sem precisar de ator) e o
culling por `--room-radius` passa a ancorar nesse ponto quando ele existe.

Medições ao tentar enquadrar o interior:

| alvo | resultado |
| --- | --- |
| ator genitivi `(0.53, -11.0)` | vazio + props passando perto |
| centro da sala 8 `(0, 30)` | vazio (só um fragmento de neve no canto) |
| cluster denso da sala 8 `(-16, 44)` | vazio (1 fragmento) |

Ou seja: com distância pequena a câmera atual **não enquadra** a geometria que
existe — e os dados confirmam que há geometria ali (22 modelos num raio de 5
unidades em `(-16, 44, 0)`; a sala 8 tem 323 modelos e pisos `TVI_Floor_01/02_0`).

Conclusão registrada: o problema agora é a **câmera**, não o carregamento.

**Câmera canônica implementada** (`make_look_at` + `make_perspective`, up `+Z`,
eye numa esfera ao redor do alvo). Dois defeitos reais apareceram na troca:

1. **Ordem de multiplicação**: com convenção de vetor-linha o combinado é
   `view * projection`; eu usava `projection * view`, o que mandava todo
   triângulo para fora da tela (12.104 triângulos processados, **0 fragmentos**).
2. **`m[15]` do `Mat4`**: a matriz identidade deixa `m[15] = 1`, então a linha
   `w` ficava `(0,0,-1,1)` e `w = -z + 1`. Com a profundidade do nível em
   unidades grandes isso também jogava tudo fora. Agora `m[15] = 0`.

Depois das duas correções a rasterização acontece de fato:
`triangles 81.144, fragments 1.391.788, drawn 1.170.004`.

Para investigar, foram adicionados `--yaw`, `--pitch` e `--exclude <substr>`
(descarta modelos de sala cujo nome contém o texto). Varredura orbital em
`(-16, 44, 2)` com `--distance 18 --pitch 0.15`:

| yaw | resultado |
| --- | --- |
| 0.0 | faixas planas |
| 1.57 | vazio |
| 3.14 | (idem, sem geometria legível) |
| 4.71 | (idem) |

Ou seja, a cobertura é assimétrica: numa direção há uma superfície enorme, na
oposta o vazio. Isso é consistente com a câmera estar **colada/entrando** numa
malha grande (terreno/`blk*`) e não com falta de geometria.

**Bug real encontrado no caminho**: alguns modelos de sala decodificam com
extensão degenerada de **3,4641e9 unidades** (`prp_collision_wall_0`,
`fxe_tree_beam_blur`, `fxe_swampcloud_p`, `fxe_snow_light`, `fxe_moonbm_s_p`,
`fxe_fire_*`). Desenhados assim, eles envolvem a câmera e o quadro vira uma
parede chapada — era isso que produzia as "faixas planas" em qualquer ângulo.
Agora o viewer **descarta modelos com diagonal > 5.000 unidades** (contados em
`missing`): `models 133` em vez de 147, `missing` sobe de 13 para 27.

Depois disso o quadro continua sendo preenchido por geometria próxima (parede a
18 unidades com FOV 0,9 cobre a tela), mas os materiais resolvem: `13` materiais,
**11 com difusa**, 5 tintados. Ou seja: não é mais problema de projeção nem de
material, e sim de enquadramento/oclusão — falta uma câmera de inspeção em
wireframe/ID por material para separar "parede real" de "malha colada na lente".

**Materiais de bloqueio**: `BLK_Master.mao` e `black.mao` (em `global.rim`) têm
**zero bindings de textura** — são volumes de bloqueio/colisão, não geometria
visível. Paredes, pilares e domos que usam `BLK_Master` (medido: `tvi_wall_01_0`,
`tvi_smdoorw_02_0`, `tvi_pil_06/10_0`, `tvi_dome_01/02_0`, `blk_05_0`) apareciam
como superfície chapada cobrindo a câmera. Agora o viewer **descarta modelos cujo
material é `BLK_Master`/`black`** (escape: `DAO_SHOW_BLOCKOUT=1`):
`models 147 → 88`, `missing 13 → 74`.

Com isso o ponto `(-16, 44, 4)` deixa de ser uma parede uniforme, mas o quadro
continua dominado por superfície próxima. A vista que **funciona de forma
confiável** é a de área inteira/overhead (é a que tem sido usada como
referência); enquadramentos "de dentro" em pontos arbitrários ainda não são
confiáveis, e não vou declarar o contrário.

O que **não** está resolvido: mesmo desenhando 1,17 M fragmentos, o quadro em
`(-16, 44, 2)` a `distance 22` sai como faixas planas — ou seja, a câmera
provavelmente está dentro/colada de uma superfície grande, e não há como
distinguir isso hoje sem testar culling (feito: `DAO_CULL=1/2` não muda) nem
sem uma câmera de inspeção orbital. Registrado como aberto.

## Tentativa de usar câmera de cutscene como oráculo (negativa)

A ideia era pegar uma posição de câmera **autorada** num `.cut` em vez de chutar
coordenadas. Sondagem: varrer os primeiros 400 dos 3.698 `.cut` procurando atores
com tag do templo (`urn200*`, `genitivi`, `cultist`).

Resultado: **0 de 400**. Ou seja, os atores de cutscene não usam as tags da área
(`urn200cr_*`), então esse casamento não serve como atalho — o vínculo correto é
por `CutActor.tag`/`index` mapeado no `.cut` + `.cut` de área, não por prefixo.

Também testado: isolar a sala 8 (`--room-radius 12`, 13 modelos) e olhar de 30
unidades com pitch 0.6 → quadro vazio; a câmera/orientação nesse ponto continua
não confiável. A vista de **área inteira** segue sendo a única reprodutível.

## `--at` agora usa coordenadas de área (mapeamento correto)

O `y_up_to_z_up` mapeia área `(x, y, z)` para **`(x, z, -y)`** (conferido na
própria matriz), e não `(x, -z, y)` como eu havia escrito antes. Com o par
trocado, um alvo em `(-16, 44, 2)` caía em `z = 44` enquanto **toda** a geometria
da área vive em `z ∈ [-96.9, 11.2]` — resultado: quadro preto, sem nenhum
fragmento. Corrigido, o mesmo `--at` passa a rasterizar de verdade
(`triangles 32.776, fragments 1.160.451`).

O que isso mostra: as vistas internas anteriores não falhavam por projeção, e sim
porque o alvo estava acima do nível. Corrigido o mapeamento, `--at (-16, 44, 2)`
a 18 unidades cai **dentro** de uma parede (faixas planas) — o próximo passo para
"olhar de dentro" é um teste de colisão de câmera (`afastar até sair da malha`)
ou usar a altura do grid de navegação como referência de piso.

## Primeiro viewer controlável (`--interactive`)

`dao-area-view --interactive` abre uma janela SDL2 e deixa **andar de verdade**:

- `W`/`S` frente/trás, `A`/`D` lateral, `←`/`→` gira a câmera, `↑`/`↓` inclina,
  `Esc` sai.
- Movimento a 1,6 m/s, aceito só quando a célula de destino é caminhável no nav
  grid (`nav_grid::is_walkable`); passos recusados são contados.
- Câmera em terceira pessoa a 6 m, alvo 1,5 m acima dos pés; conversão
  área→render `(x, y, z) → (x, z, −y)`.
- `--frames N` (loop finito) e `--auto-forward` existem para testar sem display:
  com `SDL_VIDEODRIVER=dummy` a verificação passou (60 quadros, 0,29 m andados,
  posição final `(0.69, −10.76)`), e `--offscreen` grava o último quadro.

Limite medido: com o backend **software** e `--room-radius 120` o quadro custa
centenas de ms (grade completa ≈ 1,5–2 s), então isso serve para validar a
lógica, não para jogar. Para uso real falta **swapchain Vulkan** (hoje o backend
Vulkan é só offscreen).

O quadro interno perto de `(0.53, −11.0, −3.83)` mostra um ator, esqueletos e
patches de neve **sem piso contínuo**. Investigado (ver "Sem piso no pátio"
abaixo): não é bug de carregamento — o dado não tem esse piso.

## Backend Vulkan no viewer (`--backend vulkan`)

`dao-area-view` agora aceita `--backend vulkan` e usa `create_vulkan_backend()`
(offscreen; o resultado é resolvido e apresentado pelo chamador). Roda: a cena do
salão renderiza com o backend Vulkan e grava BMP.

**Mas ainda não é equivalente ao software.** Mesma vista, mesmo tamanho
(640×480), mesmos argumentos:

```
mean abs diff 116.7   pixels differing >12: 167,629 (54.6%)
```

### Onde a divergência começa (medido)

Bisseção por número de lotes (`DAO_MAX_BATCHES`, 320×240, mesma vista):

| lotes | diff | lit software | lit vulkan |
| --- | --- | --- | --- |
| 28 | 1,3% | 76.796 | 76.735 |
| 32 | 1,4% | 76.794 | 76.721 |
| 34 | **21,5%** | 76.794 | 76.736 |
| 36 | **54,6%** | 76.543 | 61.078 |
| 40 | **54,6%** | 76.541 | 61.054 |

Ou seja: até 32 lotes a GPU bate (1,3–1,4%, ruído de amostragem); em 34 começa
erro **de cor** (cobertura igual, 21,5%); em 36+ some geometria (lit cai ~15k).

Duas causas encontradas no código do backend, ambas de alocação por draw:

1. `texture_set()` alocava **um descriptor set por draw sem textura** e não
   reusava — corrigido com `white_set_` (cache do set branco).
2. `draw_instanced()` cria **um `VkBuffer` de instâncias por draw** e nunca
   libera; com dezenas de lotes isso estoura alocações e os draws passam a ler
   estado errado. Correto é uma arena de instâncias com offset por draw (como já
   é feito com o UBO via `STORAGE_BUFFER_DYNAMIC`), não um buffer por chamada.

Corrigidos nesta rodada (higiene real, mas **sem mudar a divergência**):

- arena de instâncias por frame (`instance_arena_` + offset por draw), com
  fallback de buffer avulso quando a previsão de capacidade erra;
- `uniform_slot_` e cursor de paleta **resetados a cada frame** — antes o UBO
  wrapava depois de ~13 frames com 40 draws, e todas as instâncias de paleta
  eram escritas no offset 0 (o último draw vencia);
- `white_set_` cacheado (um set por draw sem textura).

**A bisseção por contagem enganava**: o problema é por *lote*, não por número. Com
`DAO_ONLY_BATCH`:

| lote | diff |
| --- | --- |
| `trashpile` | 0,0% |
| `prp_pot01` | 0,0% |
| `snowpack` | **21,1%** |

Ou seja, os 21,5% de "34 lotes" são só o `snowpack` entrando na lista (índice 33), e
os 54,6% de 36+ somam os lotes grandes (`tti_master` 4096×1024, `tvi_master`
4096×512). O backend passa no teste sintético de **64 draws com texturas 256×256**
(diferença 0), então não é limite de draws, de descritores nem de textura.

Por lote isolado (`DAO_ONLY_BATCH`, 320×240):

| lote | diff | lit software | lit vulkan |
| --- | --- | --- | --- |
| `trashpile` | 0,0% | — | — |
| `prp_pot01` | 0,0% | — | — |
| `tti_master` (4096×1024) | 0,0% | 76.800 | 76.800 |
| `snowpack` | 21,1% | 76.800 | 76.800 |
| `tvi_master` (4096×512) | **44,8%** | 76.523 | **60.460** |

Dois sintomas distintos, ambos por lote:

- `snowpack`: cobertura idêntica, só **cor** difere → hipótese de sombreamento/
  interpolação em superfícies quase coplanares.
- `tvi_master`: a GPU **desenha ~16k pixels a menos** → geometria sendo cortada
  ou descartada (suspeita de clipping de plano distante/próximo, já que o software
  desenha o piso distante).
- `tti_master`, `trashpile`, `prp_pot01` batem exatamente → não é limite de
  draws, descritores nem tamanho de textura; o teste sintético (64 draws, 256²)
  também passa com 0.

Plano distante testado e **descartado** como causa do `tvi_master`: com
`DAO_FAR=20000` e `DAO_FAR=1000000` o resultado é idêntico (diff 44,8%, lit
76.523 vs 60.460 nos dois casos).

Hipótese antiga (z-fighting) foi testada e **descartada**: dois quads coplanares
escolhem o mesmo vencedor nos dois backends (teste `coplanar` em
`vulkan_render_tests.cpp`). — a diferença tem cara de
z-fighting/ordem de profundidade entre backends (software e GPU empatam em z e
escolhem pixels diferentes). Precisa de teste com dois quads coplanares para
confirmar.

Medido depois: 34 lotes → **21,5%**, 40 → **54,6%** — idêntico. Ou seja, o defeito
não é churn de alocação nem cursor: `vkAllocateDescriptorSets` não falha
(`DAO_VK_DIAG=1` mostra as 34 alocações ok) e cada draw recebe sua textura.
Próximo passo para atacar de verdade: reprodução sintética em
`native/tests/vulkan_render_tests.cpp` (N meshes com texturas distintas, comparar
contra o software), onde o caso é isolável fora da cena da área.

Ou seja: o caminho GPU no viewer de área está com problema (o software continua
sendo a referência e é o que está commitado como correto). O `tint` já era
sabidamente ignorado no Vulkan; 54,6% de pixels diferentes é mais do que isso —
provavelmente textura/ordenção por item. Fica aberto como defeito conhecido, com
a medição registrada para não afirmar paridade que não existe.

## Sem piso no pátio (verificado, não é bug nosso)

Ponto do genitivi `(0.53, −11.0, −3.83)`:

- **42 modelos** de todas as `.rml` têm bounds que contêm o ponto — e **todos**
  vêm de `lak401d_0.rml`, que tem só **76 modelos**: `prp_snow*`, `prp_icicle*`,
  `TVI_Smstair_01_0`, `blk_05_0`, `fxe_swampcloud_p`.
- `lak401d_0_ll` (o "shell" do nível) **não tem malha**: GFF4 com `6000` nome,
  `6005` vazio, `6306` lista de filhos vazia, escalas 0. Ou seja, o shell é um
  marcador vazio, não geometria.
- Com o filtro de interior desligado a vista enche de **neve** (o chão do pátio é
  feito de `prp_snow*`), e mesmo assim não forma superfície contínua.

Conclusão: o piso do pátio **não está nas `rml`** (nem em modelo grande de outra
sala — a varredura por bounds cobre todas as 30). O que existe ali é neve/gelo e
adereços. Ou o terreno vem de outro sistema (heightmap/terrain ainda não
decodificado), ou a sala 0 é só decoração sobre um piso que o jogo monta por
outro caminho. Fica registrado como **lacuna de dado**, não como defeito de
carregamento — e é por isso que `--interior` piora justamente essa vista.

## Câmera: convenção final (três bugs reais corrigidos)

1. **`m[15]` da perspectiva**: a matriz de identidade deixa `m[15] = 1`, então a
   linha `w` virava `(0,0,-1,1)` e `w = -z + 1`. Agora `m[15] = 0`.
2. **Ordem do produto**: `project()` lê `m[3]/m[7]/m[11]/m[15]` para `w`, ou seja o
   rasterizador usa **coluna-vetor** (`M * p`). O combinado correto é
   `projection * view`; eu havia trocado para `view * projection`, e aí `w` vinha
   direto da linha da perspectiva (`w = -z_world`), descartando quase tudo:
   `triangles 16, fragments 0`. Depois da correção: `w = 20.5` para um vértice a
   20 unidades ✓.
3. **Eixo "up"**: é **+Y**, não +Z. Com `up = +Z` o personagem saía **deitado**;
   com `up = +Y` ele fica em pé e a área continua coerente vista de cima.
   `DAO_UP_Z=1` mantém o modo antigo para reproduzir o defeito.

Estado verificado: personagem em pé e texturizado a 5 unidades
(`--tag urn110cr_genitivi --distance 5`), área inteira renderizando de cima, e
`--at (-16, 44, 1.5) --yaw 1.57` mostrando as malhas de neve/terreno que ali
existem. O que **não** existe naquele ponto são paredes/estruturas — é terreno
isolado no `lak401d`, o que bate com a análise dos dados (sala 8 tem 323 modelos,
quase todos props de neve/gelo e terreno, e a busca por piso achou o mais próximo
a 27 m).

## Primeiro quadro legível do templo (receita)

Com a câmera corrigida, a sala maior (`lak401d_15030`, 304 modelos, caixa
`[-103.3,-36.6,-99.9]..[109.3,196,112.7]`) mostra arquitetura de verdade:

```
dao-area-view "<root>" --area urn200ar_ruined_temple --rooms --room-radius 120 \
  --limit 1 --at 3 79.7 6.4 --distance 70 --pitch 0.5 --yaw 0.6 \
  --offscreen hall.bmp --width 1000 --height 700
```

Resultado observado: piso de laje com medalhão central (anéis concêntricos,
motivos repetidos), plataformas retangulares com bordas, colunas/capitéis,
arcos e frisos com rosetas — a ruína do templo. `models 463`, `unique 73`,
`cache 390`.

### Não existe flag de "interior" no dado (verificado)

Campos conferidos, para não repetir a dúvida:

- **RML, por modelo** (`3050` → struct): `4` posição, `5` orientação, `3059`
  escala, `3061` id do modelo, `3062`/`3063` nomes de arquivo, `3109` flag,
  `3320` nome alternativo, `3321`/`3322` centro/raio dos bounds, `3326`, `3504`,
  `3505`, `3506`. **Nenhum campo de interior/exterior.**
- **Flag `3109`**: valores só `0` (2.704 modelos) e `2` (93). Os 93 com valor `2`
  são `prp_wallhang_01/03/04` (43), `fxe_moonbm_*` (22), `PRP_Snow02` (12),
  `prp_snowp01/03` (10), `fxe_tree_beam_blur` (4), `prp_icicle07` (2) — ou seja,
  FX, neve e tapeçaria: cara de flag de efeito/sombra, **não** de interior.
- **ARL, por sala** (`3016` → struct): só `3031` id, `3033` arquivo, `3140`/`3141`
  bounds.
- **ARE** (GFF3): 20 chaves (`Name`, `Tag`, `Layout`, `Map`, listas de objetos…),
  nenhuma de interior.
- **RML topo**: `3047`/`3099`/`3164` são listas de ids de sala (visibilidade/
  vizinhança), `3165`-`3167` são cor/alcance de fog, `3168`/`3169` = 0.

Conclusão: o filtro `--interior` **é heurística por nome**, porque o dado não
carrega essa distinção. O sinal mais próximo (`3109 == 2`) seleciona efeitos e
decoração, não "externo".

### Filtro por flag (dirigido por dado): `--exclude-flag 2`

O campo `3109` agora é exposto como `RoomModel.flag` (Python e C++), e o viewer
ganhou `--exclude-flag <n>`. Uso medido na vista do salão:

```
--interior --exclude-flag 2   ->  models 255, unique 67
```

Resultado visual: arquitetura (laje, medalhão, paredes arruinadas, arcos, colunas,
contrafortes) permanece legível e **sem perda estrutural** — o que sai são
sobreposições de neve/FX/tapeçaria. Como o dado diz explicitamente o que sai
(`flag == 2`), essa é a opção preferível ao filtro por nome quando se quer
justificativa nos dados; `--interior` continua como conveniência.

### Filtro de interior (heurístico): `--interior` adiciona exclusões
(`snow`, `icicle`, `treeline`, `fxe_`, `snowpack`) porque o mesmo `.rml` coloca
adereços de exterior dentro das salas. Medido na mesma vista: `models 463 → 266`,
`unique 73 → 67`; o medalhão do piso, as bases de coluna e os capitéis/arcos
ficam desobstruídos. É heurística por nome, **não** uma regra do dado.

O que ainda atrapalha o quadro: massas brancas de **neve/gelo** (props de
exterior) cobrem partes do piso e da arquitetura; são geometria colocada pelo
`.rml`, não falha de render. Para uma vista limpa de interior seria preciso
filtrar props por tipo/uso (ex.: excluir `prp_snow*`/`snowpack`) ou usar a lista
de objetos "interior/exterior" da sala.

## Registro anterior

O `--at` recebia coordenadas na mesma ordem da área (`.are`/`.rml`/nav grid:
X, Y, Z), mas o renderer trabalha no espaço trocado por `y_up_to_z_up`
(``(x, y, z) -> (x, -z, y)``). Resultado: alvo e culling caíam em lugares
diferentes (chegou a `models 0` com `room-radius`). Agora a conversão é feita
uma vez, na entrada, e vale para os dois: `center = (x, -z, y)`.

Verificação: a vista de área inteira continua renderizando
(`triangles 1.141.914, fragments 1.480.518`, tela 800×600 coberta), e com
`--at -16 44 2` o culling volta a manter geometria (44 modelos). Mesmo assim o
quadro em close continua preto — a câmera de perto segue não confiável, e essa é
a pendência real, não o espaço de coordenadas.

## Pendências

- Texturas e materiais dos modelos de sala (o caminho de material já existe no
  `dao-area-view`, falta ligar aqui).
- Recorte por frustum/oclusão: hoje tudo entra no mesmo buffer.
- Integrar com o `dao-area-view` (atores + props + cenário no mesmo quadro),
  escolhendo o ambiente correto por área em vez de `--env` manual.
- Descobrir o ambiente do templo (item acima).


## Quem o gatilho chama (cadeia do falante)

O gatilho do Genitivi guarda `TRIG_TALK_SPEAKER = urn110cr_genitivi` numa variável
local, então a pergunta seguinte é respondível por dado: **quem é esse falante e o
que ele diz.**

* `urn110cr_genitivi.utc` → `DialogResRef = urn110_genitivi`, `Plot = 1`,
  `IsPlotGiver = 1`, `TeamId = 1`.
* `urn110_genitivi.dlg` → **624 nós**, 9 raízes, cada nó com `strref` e links.

Duas correções de fato apareceram no caminho, e ambas custaram tempo:

1. **As tabelas de fala do DAO são GFF4 `TLK `**, não TLK V3 — o arquivo começa com
   `GFF V4.0` e o leitor V3 devolvia lixo (ids como 274524, 18.060 entradas
   `0xFFFFFFFF`). Lido como GFF4 (campo **19001** = lista de `STRN`; **19002** = id;
   **19003** = texto), `core_en-us.tlk` tem **69.126 entradas** com texto real
   ("Between the Tevinter Imperium, Rivain, and the Free Marches sits the nation of
   Antiva…").
2. **As tabelas são arquivos soltos** em `packages/<pacote>/data/talktables/` — o
   índice de recursos lista **zero** `.tlk`, o mesmo padrão dos `.bik`/`.fsb`.

**Resolvido**: o `strref` estava certo; a tabela errada. O nó do `.dlg` guarda o par
`{'strref': 62240, 'text': ''}` (campo 12201), e esses ids indexam a **tabela do
módulo** — `modules/single player/data/talktables/singleplayer_en-us.tlk`, com
**146.066 ids** e 194.753 entradas declaradas (acima do limite genérico de 100k do
leitor GFF4; a tabela de fala levanta esse limite). A `core_en-us.tlk` (51.846 ids)
carrega codex e UI — 62240 simplesmente não está lá.

O que o gatilho do Genitivi diz, medido:

```
[0]  urn110cr_genitivi  "My own expedition! My own team... I can't wait to get going!"
[9]  urn110cr_genitivi  "If it isn't the champion who succeeded in the quest for the Sacred Urn!"
[21] urn110cr_genitivi  "I didn't expect to see you so soon, my friend. Do you bring good news?"
```

`OWNER` e `PLAYER` no nó são **papéis**, não tags: `OWNER` resolve para a tag da
criatura que possui a conversa. As tabelas são arquivos soltos e as strings vêm com
NUL de terminação, então o leitor limpa.


## O grafo do diálogo, percorrido

Cada nó do `.dlg` guarda seus links de saída no campo **12400**; um nó com mais de um
link é onde o jogador escolhe. `walk_conversation` percorre em profundidade a partir
de uma raiz, com conjunto de visitados (grafo com laço termina) e traduz o papel do
nó: `OWNER` → tag da criatura, `PLAYER` → "player".

Trecho medido, Genitivi a partir do nó 0 (que oferece **4** réplicas):

```
[0]   urn110cr_genitivi  My own expedition! My own team... I can't wait to get going!
  [267]  player         Why are you still here then?
    [1]  urn110cr_genitivi  Oh, so much preparation! I have to gather the right team...
      [268] player         (vazio)
        [2] urn110cr_genitivi  And with this Blight and the trouble in Denerim...
  [270]  player         Have you learned anything more about the Urn?
    [4]  urn110cr_genitivi  No, I haven't been able to go back. I am re-reading all the books...
```

As réplicas vazias (168847, 168848, 168850) **existem** na tabela com texto vazio:
são os nós "continuar" do editor, não falha de leitura — vale registrar para não
caçar defeito onde não há.

Ainda não avaliado no percurso: as **condições e scripts** presos aos nós. Isso
precisa da VM no laço, e é o que decide quais réplicas o jogador realmente vê.


## O gatilho roda até o fim

O que faltava não era decodificação: era **estado que o runtime precisa possuir**.
`GameState` carrega herói, seguidores, habilidades modais ativas e o módulo, e com
isso quatro chamadas param de derrubar o script:

| id | assinatura (`script.ldf`) | resposta |
|----|---------------------------|----------|
| 129 | `int IsFollower(object)` | 1 se a criatura está em `followers` |
| 502 | `object GetHero()` | o herói do estado, ou objeto inválido |
| 224 | `object GetModule()` | o módulo do estado |
| 726 | `int IsModalAbilityActive(object, int)` | 1 se a habilidade está ativa para aquela criatura |

Resultado medido em `gen00tr_talk.ncs`: **`halted retn`, 168 instruções, 1 decisão
(`8 == 8` → verdadeiro), 0 escritas** — e o mesmo com ou sem herói no estado. Antes o
script morria na instrução 140.

A semântica aqui é honesta e precisa ser lida assim: **este runtime não tem partido
nem habilidade modal ligada**, então `IsFollower` é falso e `IsModalAbilityActive` é
zero porque nada foi ligado — não porque o jogo diga isso. Quando o runtime ganhar
habilidades e partido de verdade, essas respostas passam a vir da simulação.


## O walker de NCS no C++, com paridade exata

O oráculo em Python já andava os scripts; a regra do projeto exige que o runtime
faça o mesmo, byte a byte. `native/src/content/ncs.cpp` repete o walker com a tabela
de **51 opcodes** e as mesmas larguras de operando, e `script_digest` reproduz o
`mix` do Python (cada valor vira oito bytes little-endian de FNV-1a 64; strings
entram tamanho + byte a byte).

Varredura medida em `packages/core/data/designerscripts.rim`:

```
scripts 253  compared 253  failed 0  mismatched 0
gen00tr_talk.ncs  length 9106  instruções 1363  strings 88  digest bbbcd842c51c2b03
```

O teste nativo (`dao-ncs-tests`) fixa um script sintético com o mesmo digest do
oráculo (`0c8af765a972e9c1`) e rejeita assinatura errada, comprimento declarado além
do payload e opcode desconhecido. A VM em C++ ainda não existe; o walker é o primeiro
pedaço dela.


## `script.ldf` no C++, e as 11 declarações que o scanner perdia

A tabela de ações agora existe no runtime: `native/src/content/script_ldf.cpp` lê
`<tipo> <nome>( <params> ) = <id>;`, com "a última declaração vence" e merge que
preserva o primário.

Paridade medida:

```
script.ldf    653 ações  digest 7f69b6c4edc6b8e4
cscript.ldf   160 ações  digest b1c7b52809757e9a
```

O primeiro scanner em C++ devolveu **642** ações contra 653 do oráculo. A causa: 11
declarações do arquivo da BioWare põem **espaço entre o nome e o parêntese**
(`int Foo (int a)`), e o scanner exigia `'('` imediatamente após o nome. O regex do
Python aceitava `\s*\(`. Não era diferença de semântica, era sensibilidade a
formatação — o mesmo tipo de perda silenciosa que já apareceu na pilha da VM. Corrigido
com `skip_spaces` antes do teste do parêntese; agora os dois lados dão o mesmo
conjunto e o mesmo digest.


## A VM no C++ e a varredura comportamental

O runtime agora executa scripts: `native/src/content/script_vm.cpp` repete o modelo de
pilha do oráculo (slots pré-alocados, `sp`/`bp`, `cpdownsp` escrevendo sem liberar,
`movsp` liberando, `jsr`/`retn`), a aritmética/comparação/lógica/bitwise e as rotinas de
motor sobre `GameState`.

A verificação não é "roda um script e parece certo": os dois lados rodam **todos** os
scripts de `designerscripts.rim` com a mesma tabela (vazia) e sem evento, e comparam
instruções executadas, motivo da parada, decisões (offset, operandos, operador, ramo) e
escritas de variáveis locais.

```
scripts 253  mismatched 1
gen00tr_talk.ncs  168 instruções  retn  1 decisão (8 == 8)  0 escritas
```

A varredura acusou **uma** divergência (`ai_enable.ncs`) e ela levou a um defeito real,
presente nos **dois** lados: a ordem dos argumentos. `arguments` é montado desempilhando,
o que devolve os parâmetros **em ordem** — o primeiro parâmetro sai primeiro. Logo:

* `GetLocalInt(oObject, sVarName)` → o nome é o **último** argumento;
* `SetLocalInt(oObject, sVarName, nValue)` → o nome fica **antes do valor**.

Medido no próprio código: em `gen00tr_talk` offset 320 o compilador empilha o nome
`TRIG_TALK_REPEAT` e **depois** o objeto (const 0), e em 8605 empilha valor, nome e
objeto; em `ai_enable` offset 53, `GetModule` (224) entra como primeiro parâmetro de
`SetLocalInt` (64, argc 3). Os dois VMs liam `arguments[0]` como nome — ou seja, o
objeto — e **acertavam por acidente** porque o valor lido caía no default 0.

Depois da correção: **253 / 253 scripts idênticos**, e o gatilho do Genitivi continua
em 168 instruções, `retn`, uma decisão e zero escritas.

Além da varredura — que depende da instalação — a VM tem teste **hermético**
(`native/tests/script_vm_tests.cpp`, ctest `script-vm`): seis payloads montados byte a
byte, com os mesmos valores que o oráculo produz. Ele fixa o que a varredura só
encontra por acidente: qual argumento é o nome numa leitura de local, que escrita de
local registra e devolve o valor, que `add` de duas strings concatena, que `cpdownsp`
fora da pilha viva falha, e que a guarda de evento grava a decisão `8 == 8` com o ramo
tomado.

Um defeito real apareceu na varredura e foi corrigido nos dois lados: um script do jogo
aplica `neg` a uma string, e o oráculo morria com `TypeError`. Agora ambos param no
mesmo offset com `ScriptVmError` — aritmética sobre não numérico é falha do script, não
zero silencioso.


## O gatilho rodando no runtime, sem o oráculo

O último elo era juntar os dados no lado C++: `native/src/world/trigger_state.cpp` lê a
linha do ARE (que coloca o gatilho e pode sobrescrever variáveis), o template `.utt`
(defaults mais `EventScript`) e o script compilado, e entrega a `Machine` do runtime.
`AreaObject` passou a carregar o `VarTable` do próprio objeto, porque um mesmo `.utt`
serve gatilhos configurados de formas diferentes.

### Troca de área é script, não dado (fase 41.14)

Nenhum waypoint, placeable ou `.utt` do castelo Cousland carrega `LinkedTo`,
`Transition` ou `Target`: a troca de área é a ação
`int DoAreaTransition(string sArea, string sWaypointTag)`, **745** em `script.ldf`.
O VM registra o pedido (`ExecutionResult::transitions`) e devolve 1; carregar a área
é decisão do host. `dao-trigger-run` imprime a lista `transitions`.

Estado dos gatilhos medidos com o evento 8 (`EVENT_TYPE_ENTER`):

| gatilho | script | para em |
|---|---|---|
| `bhn100tr_start` | `bhn100tr_start` | `retn` (54 instruções) |
| `bhn100tr_night_transition` | `bhn100tr_night_transition` | `GetPlotEntryName` (665) |
| `bhn100tr_fergus_init` | `gen00tr_talk` | `retn` (168 instruções) |

`HandleEvent` (121) é reconhecida e **não** repassada — o runtime não tem registro de
script por objeto, então o que o handler faria continua não acontecendo.

Medido com `dao-trigger-run <root> urn200ar_ruined_temple urn200tr_genitivi_intro`:

```
template urn200tr_genitivi_intro   script gen00tr_talk
variáveis 17                       instruções 168   retn
decisão    8 == 8, tomada          escritas 0
```

Os mesmos números que o oráculo dá para o mesmo gatilho — mas agora a cadeia inteira é
do runtime: `ARE` → `.utt` → `.ncs` → VM → `GameState`, sem Python no caminho.

Ainda fora do runtime, para não dar a impressão de que está pronto: o diálogo (`.dlg`
mais tabela de fala do módulo) é lido só no oráculo, e as condições dentro dos nós do
diálogo não são avaliadas em lugar nenhum.


## O diálogo no runtime

`native/src/content/dialog.cpp` lê o `.dlg` (GFF4) e `walk_dialog` percorre o grafo a
partir de uma raiz, resolvendo cada linha pela tabela de fala do **módulo** (com a
`core` como base, o módulo vencendo). Rótulos medidos: raízes **0x2EE0**, nós
**0x2EE2**, fala **0x2FA9**, falante **0x2FAA**, ouvinte **0x2FAB**, links **0x3070**.

Uma correção de leitura custou três tentativas e vale registrar: o campo de fala
**não** é um struct genérico com `strref`/`text` — é uma **referência de talk**
(`ValueKind::tlk`), que carrega só o id; o texto mora na tabela do módulo. O oráculo
expõe o mesmo campo como `{"strref": n, "text": ""}`, o que sugeria um struct e me fez
procurar campos nomeados que não existem.

Medido com `dao-dialog-walk <root> urn110_genitivi --start 0 --owner urn110cr_genitivi`:

```
624 nós, 9 raízes        nó 0: 4 respostas
[0]   urn110cr_genitivi  "My own expedition! My own team... I can't wait to get going!"
[267] player            "Why are you still here then?"
[1]   urn110cr_genitivi  "Oh, so much preparation! I have to gather the right team..."
[268] player            (vazio — nó de continuação)
```

As mesmas linhas, na mesma ordem, que o oráculo produz. O que continua fora: as
**condições** dos nós não são avaliadas em nenhum dos dois lados, então o passeio
mostra todas as respostas alcançáveis, não as que um save específico veria.


## Onde estão as condições do diálogo (medição sobre 1.835 `.dlg`)

Antes de inventar um sistema de condições, varri **todos os 1.835 `.dlg`** do jogo
procurando por qualquer referência a script ou condição nos nós:

```
marcadores b'SCRP' / b'cond'     0 arquivos
strings não-GUID nos nós         12100 (rótulo da linha, 15.667)
                                 12202/12203 (falante/ouvinte, 4.853 / 1.023)
                                 12218 (retrato .dds, 40)
```

Nenhum `.dlg` carrega condição nem script. O que existe é: rótulo de linha, papel ou
**tag** do falante, ouvinte, fala (referência de talk), links, VO e um retrato. As
condições que decidem quais respostas aparecem **não estão no payload** — elas vivem na
lógica de módulo (flags de plot e os scripts que conversam com o `SendGameEventRunDatabase`),
fora do `.dlg`.

Consequência prática, e é a razão de registrar isto em vez de implementar: o passeio
que o runtime faz hoje é **tão completo quanto o dado permite**. Não falta um campo por
decodificar; não há campo. Implementar "condições de diálogo" exigiria o modelo de plot
e de eventos do módulo, que é outro trabalho — e é onde o próximo passo realmente está.


## O que o script precisa do motor (medido, não suposto)

Com o gatilho rodando, a pergunta virou: **quanto dos 253 scripts o VM consegue
executar?** A resposta mudou ao implementar só o que o dado determina:

| rotina | assinatura (`script.ldf`) | o que o VM faz |
|--------|---------------------------|----------------|
| 102 | `string SubString(string, int, int)` | recorta a string |
| 103 | `int FindSubString(string, string, int)` | devolve o índice ou −1 |
| 117 | `object GetEventObject(event, int)` | objeto do evento, ou inválido |
| 175 | `void SendGameEventRunDatabase(int, object, object, int, int, string, string, string)` | **registra** o evento em `result.dispatched` |
| 211 | `object GetObjectByTag(string, int)` | objeto registrado, ou inválido |

Mais `nop2`/`op2e` (0x2D/0x2E), que a varredura de bytes já tinha medido com largura
zero.

Resultado medido em `designerscripts.rim`, com contexto de evento
(`trigger_enter`, tipo 8, criador preenchido):

```
completam (retn)        57 de 253      (5 sem evento nenhum)
cauda: 104 (28)  399 (28)  96 (16)   …
```

Um defeito real apareceu nessa medição e valeu a correção: `IsObjectValid` de uma
referência **sem tag** (`OBJECT_INVALID`) dava **1** no oráculo e **0** no C++ — o
oráculo criava um `ObjectState` de fallback para qualquer `ObjectRef`, até para o
vazio. Isso fazia `showstats.ncs` tomar ramos diferentes nos dois VMs. Agora os dois
dizem 0: referência sem tag não é válida.

A cauda restante é IA, efeitos, música e temporizadores — estado que o runtime não
possui, e implementar por palpite seria pior do que parar aqui.


## Rotinas de texto, e duas divergências que valeram achado

Segundo lote, todas determinadas por `script.ldf`: `GetStringLength` (96),
`StringToInt` (51), `IsStringEmpty` (104), `GetEventInteger` (113),
`GetEventString` (119) e `SetMusicIntensity` (486, registrada como evento
`music_intensity` para a camada de áudio).

Dois defeitos apareceram na varredura e foram corrigidos:

1. **`GetStringLength` conta bytes, não caracteres.** O oráculo usava `len(str)` e o
   runtime, bytes; em qualquer linha acentuada o resultado divergia e o script tomava
   outro ramo. Agora o oráculo mede `len(text.encode("utf-8"))`, como o motor.
2. **A mensagem de opcode desconhecido imprimia decimal com prefixo hexadecimal** —
   `0x32` (50) saía como `"0x50"`, o que me fez caçar instrução inexistente por várias
   medições. Formatado em hexadecimal nos dois lados.

Com contexto de evento: **63 de 253** scripts completam.

**Aberto, com evidência**: `astest.ncs`. A escrita `SetLocalString(oObject,
"RUNSCRIPT_VAR", <valor>)` acontece nos dois lados, mas a leitura em 504 devolve `"1"`
no oráculo e `""` no runtime — ou seja, o valor gravado difere. Não fechei isso; fica
registrado em vez de escondido atrás de um número arredondado.
