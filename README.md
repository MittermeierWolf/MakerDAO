# Dragon Age Origins Port

Projeto de pesquisa para uma reimplementação nativa e multiplataforma de
*Dragon Age: Origins Ultimate Edition* para Linux e Windows.

## Estado atual

O projeto está na fase de engenharia reversa do executável Windows v1.05 e de
construção incremental do port. Os leitores de formato e validadores estão em
Python; o núcleo nativo começou em C++20 pela camada de containers. Nenhum
código derivado do executável original está neste repositório.

O alvo analisado localmente é fornecido pelo usuário e não é distribuído pelo
projeto. Consulte [`docs/reverse-engineering/phase-1.md`](docs/reverse-engineering/phase-1.md)
para a identidade do artefato e os resultados iniciais.

O fluxo do launcher e dos instaladores de DLC está documentado em
[`docs/reverse-engineering/phase-2-launch-and-dlc.md`](docs/reverse-engineering/phase-2-launch-and-dlc.md).

Os achados sobre manifests, DLCs e o gerenciador de recursos estão em
[`docs/reverse-engineering/phase-3-content-manager.md`](docs/reverse-engineering/phase-3-content-manager.md).

O índice lógico de recursos está documentado em
[`docs/reverse-engineering/phase-5-resource-index.md`](docs/reverse-engineering/phase-5-resource-index.md).

A configuração de módulo em GFF V4.0 (`CIF`) está documentada em
[`docs/reverse-engineering/phase-6-gff-module-config.md`](docs/reverse-engineering/phase-6-gff-module-config.md).
O mapeamento das áreas para ambientes, layouts, salas, texturas e colisão está
em [`docs/reverse-engineering/phase-7-area-resources.md`](docs/reverse-engineering/phase-7-area-resources.md).
A proteção do executável Steam (`.text` cifrado, stub em `.bind`) está em
[`docs/reverse-engineering/phase-8-executable-protection.md`](docs/reverse-engineering/phase-8-executable-protection.md).

O núcleo nativo começa pela camada de containers, validada byte a byte contra
os leitores Python: consulte
[`docs/native/phase-1-container-core.md`](docs/native/phase-1-container-core.md).

Além dos containers e do GFF, o port lê a geometria e os assets de cena: malhas
(`.msh`), modelos/hierarquia (`.mmh`), materiais (`.mao`), texturas (`.dds`),
esqueleto e pesos de skinning (`.mmh`) e clipes de animação (`.ani`). Um
renderizador headless em software (`dao-view`, com janela SDL2 opcional) carrega
modelo + material + textura, grava BMP (`--offscreen`), compõe vários modelos numa
cena e aplica poses de bind/demo. A animação de 32 bits (animais) e 64 bits
(humanoides) está decodificada e validada (paridade Python/C++ e render)
([`docs/native/phase-22-animation.md`](docs/native/phase-22-animation.md)). Os
grafos de conversa (`.dlg`) têm leitor nativo validado, com digest idêntico ao
oráculo
([`docs/reverse-engineering/phase-23-dialog.md`](docs/reverse-engineering/phase-23-dialog.md)).
As cutscenes (`.cut`, `CUT V1.0`) têm leitor
nativo validado (stage, atores, trilhas e curvas `CURV`; digest Python↔C++)
([`docs/reverse-engineering/phase-24-cutscene.md`](docs/reverse-engineering/phase-24-cutscene.md)).
Os blend trees de cutscene (`.cub`, `ANBT V1.0`) também têm leitor nativo validado
([`docs/reverse-engineering/phase-25-cub.md`](docs/reverse-engineering/phase-25-cub.md)).
A montagem `.cut`→`.cub`→`.ani` (plano jogável + amostragem de canais) está em
[`docs/native/phase-26-cutscene-assembly.md`](docs/native/phase-26-cutscene-assembly.md).
O inventário da interface está feito: a UI é Scaleform GFx (68 `.gfx`, contêiner
`CFX` + SWF sem cabeçalho), sem `.bik` nem áudio indexados
([`docs/reverse-engineering/phase-27-gui-inventory.md`](docs/reverse-engineering/phase-27-gui-inventory.md)).

O mundo jogável começa a se montar sozinho: variantes de recurso (`_m`/`_f`,
`_ll`, `_lowlod`) resolvidas com preferência explícita
([`phase-28`](docs/reverse-engineering/phase-28-resource-variants.md)); atores de
cutscene ligados por `Tag → TemplateResRef → .utc → aparência`
([`phase-29`](docs/reverse-engineering/phase-29-cutscene-actor-binding.md));
corpos humanos montados a partir do equipamento (`.uti` → tabela de variação →
malhas, mais cabeça e slots nus)
([`phase-30`](docs/reverse-engineering/phase-30-humanoid-body-parts.md));
colocação de objetos de área com posição + quaternion
([`phase-33`](docs/reverse-engineering/phase-33-area-placement.md)); e a primeira
cena de área renderizada — creatures resolvidos, montados, texturizados por
material e desenhados nas posições da área
([`phase-34`](docs/native/phase-34-area-actor-scene.md)).

Duas correções de premissa ficaram registradas com evidência: `_ll`/`_lowlod`
**não** são níveis de LOD (não existe um único par `X`/`X_ll` na instalação) e a
ordem de containers de patch é por número (patch003 vence patch002). A cabeça
viva também foi resolvida: não é `apr_base` `10050` (esse é o toco de
decapitação), e sim a composição **UHM (face) + UEM (olhos) + ULM (cílios)** mais
o cabelo escolhido, descrita nos presets `.mop` listados por
`chargenmorphcfg.xml`.

## Como executar

A instalação do jogo nunca é escrita; todo caminho abaixo só lê dela. O primeiro
argumento de toda ferramenta é o diretório da instalação.

Em **fish** (o shell desta sessão), defina a variável antes de usar — `$ROOT`
vazio é o erro `no install root given`:

```fish
set -gx ROOT "/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition"
```

Em **bash/zsh**, o equivalente:

```bash
export ROOT="/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition"
```

Build (uma vez, e depois a cada mudança):

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
```

### O jogo (`dao-game`)

O shell do jogo: mostra o menu inicial real, navega por teclado e entra no mundo.

```bash
# 1. assa o quadro do menu (uma vez por mudança de resolução/modo)
PYTHONPATH=src .venv/bin/python native/tools/bake_menu.py "$ROOT" native/build/menu/title --mode start

# 2. abre a janela do jogo
./native/build/dao-game "$ROOT" --menu native/build/menu/title
```

Teclas: `↑`/`↓` (ou `W`/`S`) movem o foco, `Enter` ativa, `Esc` sai. `New Game`
abre a escolha de origem (as seis, com a área onde cada história começa):

```
1 Human Noble      bhn100ar_castle_cousland
2 Dalish Elf       bed200ar_dalish_camp
3 City Elf         den300ar_elven_alienage
4 Mage             bhm500ar_tower_harrowing
5 Dwarf Noble      bdn120ar_royal_palace
6 Dwarf Commoner   bdc200ar_slums
```

`1`-`6` (ou `↑`/`↓`) escolhem, `Enter` abre a área, `Esc` volta ao menu. A lista de
origens é desenhada com a fonte 5x7 do runtime
(`native/include/dao/ui/font5x7.hpp`), com a escolha em dourado; `Quit` fecha,
`Load Game` avisa que não há save. `--area <nome>` pula a escolha e vai direto,
`--dry-run` só imprime o comando, `--activate`/`--pick N` injetam teclas para
testar sem janela.

O `dao-game` procura o `dao-area-view` **ao lado do próprio binário**, não no
`PATH` (foi o que fez `sh: dao-area-view: command not found`); `--viewer <caminho>`
força outro.

Teclado: as teclas de jogo são lidas por **scancode**, não por keysym
(`dao/input/keyboard.hpp`). No Wayland o compositor pode entregar `keysym` 0 para
letras — setas e modificadores continuam resolvendo —, o que deixava WASD morto.
Se alguma tecla ainda não responder, rode com `DAO_KEY_DEBUG=1`: cada tecla
imprime `sym`, `scancode` e a tecla efetiva, o que mostra se o evento chega e como
foi interpretado.

### Ver uma área (`dao-area-view`)

```bash
# imagem parada (1920x1080) em native/build/scratch/area.bmp
./native/build/dao-area-view "$ROOT" --area urn200ar_ruined_temple \
  --rooms --room-radius 60 --interior --limit 1 \
  --at 3 79.7 6.4 --distance 20 --width 1920 --height 1080 \
  --offscreen native/build/scratch/area.bmp

# janela ao vivo (Vulkan), com câmera livre
./native/build/dao-area-view "$ROOT" --area urn200ar_ruined_temple \
  --rooms --room-radius 60 --interior --limit 1 \
  --at 3 79.7 6.4 --distance 20 --fly --present --width 1920 --height 1080
```

`--offscreen` grava a imagem; `--present` abre a janela Vulkan. `--fly` e
`--interactive` ligam a câmera livre (`F` alterna fly/walk, `WASD` move, `Q`/`E`
descem/sobem, `Shift` acelera) e por isso são exclusivos com `--offscreen` — em
modo interativo o quadro vai para a tela, não para o arquivo. A lista completa de
opções sai com `dao-area-view` sem argumentos.

O HUD (área, modo, quadro, posição do olho e do jogador, distância viajada,
bloqueios, alvo mais próximo e a linha de controles) é desenhado como geometria em
espaço de tela — quads de glifo com blending e sem teste de profundidade —, então
aparece igual na janela, no `--offscreen` e no caminho `--present`, onde os pixels
nunca voltam para a CPU. A escala acompanha a altura do quadro (1x a cada 480
linhas), então 1080p sai em 2x. `DAO_HUD_DEBUG=1` imprime viewport, escala e o
primeiro vértice do HUD.

**Física (decidido, ainda não integrado).** O solver será o **Jolt Physics** (MIT),
alimentado pelos nossos leitores do dado cozido do jogo — `.phy` (GFF4 `PHY V0.1`
com chunks `NXS`/`MESH`), `.opf` e o blob `NXUSTREAM` do `.arl`. Nenhum PhysX atual
abre essa serialização 2.8, então o leitor é nosso com qualquer motor; o que se evita
é reescrever o solver. Justificativa, alternativas e plano em etapas:
`docs/native/phase-42-fisica-e-estado.md`.

**Fonte.** O texto da HUD usa um TTF do sistema via FreeType (opcional no build):
19 px a 1080p, sem blocos. `--font <arquivo.ttf>` escolhe outro arquivo e `--no-font`
volta para a fonte 5x7 embutida. Sem FreeType instalado o build continua, só com a 5x7.

**Conversas.** `T` abre o diálogo da criatura mais próxima que tenha um
(`DialogResRef` no `.utc`; `Conversation` é o campo de placeable), `Espaço` avança,
`1`–`9` escolhem a resposta quando o nó oferece várias, e `Esc` fecha. As falas e as
opções vão também para o terminal; `--talk` / `--talk-advance N` abrem e avançam uma
conversa no quadro parado (escolhendo a primeira resposta quando há ramo), que é como
isso se verifica sem teclado. Nós sem texto são pulados.

**Custo por quadro.** O caminho por software rasteriza na CPU e copia o quadro
inteiro para a textura a cada frame; o caminho `--present` entrega o quadro à
swapchain na GPU, sem readback. Medido nesta máquina (20 criaturas):

```
1280x720   draw 1,34 ms + resolve 1,01 ms   quadro 3,2 ms   ~312 fps (sem limite)
1920x1080  draw 2,88 ms + resolve 1,08 ms   quadro 5,6 ms   ~179 fps (sem limite)
```

Para ver isso na sua máquina: `DAO_FRAME_STATS=1`. Para limitar (e parar de
esquentar), `--fps N`; o padrão é **60** no caminho por software e **0** (vsync)
quando `--present`. `--fps 0` remove o limite.

`dao-game` inicia o visualizador com `--present` (GPU) por padrão: o caminho por
software rasteriza na CPU, e é isso que esquenta a máquina. `--software` força o
caminho por CPU; se a janela Vulkan falhar, o `dao-game` repete a execução no
software em vez de deixar o jogador sem nada (falha por argumento inválido não é
repetida).

A janela abre em 1920x1080 e o mesmo tamanho é repassado ao visualizador da área;
`--width`/`--height` mudam isso e `--fullscreen` usa o tamanho do monitor. O menu
mantém o espaço de coordenadas do próprio filme (1024x768) e é escalado pela SDL,
porque as posições das linhas vêm das matrizes compostas do `.gfx`.

Sem raiz de instalação o `dao-game` recusa na hora, em vez de abrir o menu e falhar
só ao entrar na área. Em fish, `"$ROOT"` com `ROOT` não definida vira argumento
vazio — use `set -x ROOT '/caminho/Dragon Age Ultimate Edition'`.

Não force `SDL_VIDEODRIVER` na sessão gráfica: sem a variável o SDL escolhe
sozinho (nesta máquina, `wayland`). Use `SDL_VIDEODRIVER=dummy` apenas para
testes headless, junto de `--frames N`.

## Núcleo nativo

O port é C++20. O Python não vai para o runtime: ele permanece como ferramenta
de engenharia reversa e oráculo de validação. O núcleo nativo já lê containers
ERF/RIM V2.0, V2.1 e V2.2, descomprime payloads V2.1 com zlib, interpreta GFF
V3.2 (`ARE`) e lê a estrutura GFF V4.0 (`CIF`, `ARL`, `RML`, `PHY`).

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure

native/build/dao-container-scan "<root>" --json
native/build/dao-container-scan --list "<root>/packages/core/env/lak100d/lak100d.rim"
native/build/dao-gff3-dump "<area.are>" --summary
native/build/dao-area-scan "<root>"
native/build/dao-gff4-scan "<root>"
```

Na instalação de referência o scanner encontra 10.506 containers, 309.667
entradas e 0 erros, com os mesmos números do Python. O leitor de áreas lê 680
arquivos `.are`, 81.220 objetos e reproduz o digest do oráculo Python arquivo a
arquivo. O leitor GFF4 valida a estrutura de 29.767 arquivos (451.275 templates,
3.040.932 campos) com digest idêntico ao oráculo. Os detalhes estão em
[`docs/native/phase-2-gff3-core.md`](docs/native/phase-2-gff3-core.md) e
[`docs/native/phase-3-gff4-structure.md`](docs/native/phase-3-gff4-structure.md).
O leitor GFF4 e o modelo de campanha ficam em `src/dao_port/gff4.py` e
`src/dao_port/module_config.py`:

```bash
PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" --summary --pretty

PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" \
  --validate --root "<root>" --pretty
```

A validação usa resolução case-insensitive e não abre os RIMs, apenas confere
os caminhos derivados da árvore de áreas.

Os recursos de cada área e a metadata dos arquivos `ARL` são lidos por:

```bash
PYTHONPATH=src python3 -m dao_port.area_resources \
  "<root>/modules/single player/singleplayer.cif" \
  --root "<root>" --pretty

PYTHONPATH=src python3 -m dao_port.area_layout \
  "<root>/packages/core/env/lak100d.arl" --summary --pretty

PYTHONPATH=src python3 -m dao_port.room_layout \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_3_0.rml --summary --pretty

PYTHONPATH=src python3 -m dao_port.navigation \
  "<root>/packages/core/env/lak100d.arl" --pretty

PYTHONPATH=src python3 -m dao_port.physics_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.collision_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.phy_scene \
  "<root>/packages/core/env/lak100d/lak100d.rim" --list

PYTHONPATH=src python3 -m dao_port.phy_scene \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_18_1.phy --shapes --limits --pretty

PYTHONPATH=src python3 -m dao_port.model_collision \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_2_1.rml --model lak100d_18_1 --pretty

PYTHONPATH=src python3 -m dao_port.area_collision \
  "<root>/packages/core/env/lak100d" --root "<root>" --no-model-list --pretty

PYTHONPATH=src python3 -m dao_port.area_scene \
  lak100d --root "<root>" --rooms --pretty

PYTHONPATH=src python3 -m dao_port.resource_manager \
  "<root>" --addin dao_prc_cp_1 --resolve ace_arch01_0.phy --read --pretty

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --area lak100d --area den510c -v

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision -v

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision --templates

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision \
  --templates --template-references

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision \
  --templates --resolve-locstrings --language en-us

PYTHONPATH=src python3 -m dao_port.area_objects \
  "<root>/modules/single player/data/al_arl01al_redcliffe_villag.rim" \
  --entry arl100ar_redcliffe_village.are --pretty

PYTHONPATH=src python3 -m dao_port.area_templates \
  "<root>" --template abomination_a.utc --pretty
```

`runtime` é o esqueleto do runtime: mantém a raiz, o gerenciador de recursos e
o carregador de áreas no mesmo objeto, monta o índice uma vez e registra o tempo
de cada etapa. O índice fica em cache gzip em `$DAO_PORT_CACHE`,
`$XDG_CACHE_HOME/dao-port` ou `~/.cache/dao-port` (nunca dentro da instalação) e
é invalidado por uma impressão digital dos arquivos; `--no-cache` força a
reconstrução. Com `--campaign`, os valores de `--area` são nomes de área do
`singleplayer.cif` (por exemplo `arl100ar_redcliffe_village`) e o runtime os
mapeia para o ambiente correspondente; `--objects` acrescenta os objetos do
`.are` do RIM de layout (criaturas, placeables, triggers, waypoints, sons e
stages). `area_objects` lê esse `.are` (GFF V3.2) diretamente de um arquivo ou
de uma entrada de container. `area_templates` lê `.utc`, `.utp`, `.utt` e `.utm`
resolvidos pelo índice; mantém a árvore GFF3 completa e expõe `LocName` como
locstring. `talk_table_set` seleciona as tabelas do módulo/pacotes/Addins com
idioma exato e mantém a variante `_f` separada; `--resolve-locstrings` liga os
ids de `LocName`/`Description` a esse conjunto e expõe fontes e conflitos, sem
fallback de idioma. `--template-references` resolve `Conversation`/`DialogResRef`
para `.dlg` e `EventScript` para `.ncs` apenas como existência, sem ler nem
executar o alvo. `phy_scene` lê os `.phy` dos modelos,
`model_collision` os coloca em espaço de mundo pela pose da sala e do modelo,
`area_collision` junta a estática do `.opf` com todos os modelos da área, e
`area_scene` reúne `ARL`, `NAVI`, salas e colisão em uma descrição única da
área. `resource_manager` é a
busca voltada ao runtime: aplica camada, `Priority`, idioma, `Enabled` e escopo
de Addin, e lê o payload vencedor em memória. Use `-v` para ver cada blob,
container resolvido e contagem de geometria.

Os formatos gráficos e o renderizador têm ferramentas nativas próprias, cada uma
com um `compare_*.py` que confere o digest contra o oráculo Python:

```bash
# leitores de assets (arquivo único ou varredura com --scan)
native/build/dao-mesh     "<root>" --scan --limit 200
native/build/dao-dds      "<root>" --scan --limit 200
native/build/dao-material "<root>" --scan --limit 300
native/build/dao-model    "<root>" --scan --limit 200
native/build/dao-skeleton "<root>" --scan
native/build/dao-skin     "<root>" --scan          # esqueleto + pesos + deformação
native/build/dao-anim     "<root>" --scan          # clipes .ani (paridade de bytes)
native/build/dao-anim     "<root>" --anim c_chicken.wkf.ani
native/build/dao-cut      "<root>" --cut 012.cut --verbose   # cutscene (.cut)
native/build/dao-cut      "<root>" --scan --limit 50
native/build/dao-cub      "<root>" --cub 117087.cub --verbose   # blend tree (.cub)
native/build/dao-cub      "<root>" --scan --limit 50
native/build/dao-assemble "<root>" --cut 100082_morrigan_enters.cut --verbose
native/build/dao-assemble "<root>" --scan --limit 20
native/build/dao-dialog  "<root>" --dlg alistair_main.dlg --verbose   # grafo .dlg
native/build/dao-dialog  "<root>" --scan --limit 50
native/build/dao-actors  "<root>" --cut 100082_morrigan_enters.cut     # ator → .utc → aparência → malha
native/build/dao-actors  "<root>" --cut 118140_isolde_stop.cut --area arl230ar_castle_upstairs.are
native/build/dao-actors  "<root>" --scan --verbose --limit 20
PYTHONPATH=src .venv/bin/python native/tools/compare_actors.py "<root>"   # digest C++ vs oráculo

# renderizador headless (z-buffer em software) e composição de cena
native/build/dao-view "<root>" --model plc_dwarfcrown --offscreen crown.bmp
# quadro de cutscene: clipe escolhido do .cub, modelo vem de fora (atores são tools_null)
native/build/dao-view "<root>" --model c_doga_0 --cut 100082_morrigan_enters.cut --node 11 --time 0.4 --offscreen dog.bmp
native/build/dao-view "<root>" --model c_chickena_0 --model c_doga_0 \
  --model plc_dwarfcrown --offscreen scene.bmp
native/build/dao-view "<root>" --model c_chickena_0 --pose demo --offscreen pose.bmp
native/build/dao-view "<root>" --model c_chickena_0 --anim c_chicken.wkf.ani \
  --time 1.0 --offscreen anim.bmp   # animação de 32 bits (animais)
# skinning na GPU com a paleta real do esqueleto (software ou Vulkan)
native/build/dao-view "<root>" --model c_chickena_0 --anim c_chicken.wkf.ani \
  --time 0.4 --gpu-skin --backend vulkan --offscreen anim_gpu.bmp
# colocação pela área (posição + quaternion do objeto) e vista de frente
native/build/dao-view "<root>" --assemble --model hf_rob_chaa_0 --model hf_boo_lgta_0 \
  --area urn200ar_ruined_temple --object 3 --offscreen placed.bmp
native/build/dao-view "<root>" --assemble --model hf_rob_chaa_0 \
  --morph hf_genfl_leliana.mor --yaw 3.74 --offscreen leliana.bmp
# ^ cabeça vinda do .mor: meshes (face/olhos/cílios/cabelo) e tint do cabelo
# cena de área: creatures colocados, montados e texturizados por material
native/build/dao-area-view "<root>" --area urn200ar_ruined_temple --limit 25 \
  --distance 6 --offscreen area.bmp
native/build/dao-area-view "<root>" --area urn200ar_ruined_temple --limit 6 \
  --idle --distance 9 --offscreen area_idle.bmp   # idle por ator (clipe+fase)
```

Validadores (saem diferente de 0 em qualquer divergência):

```bash
PYTHONPATH=src python3 native/tools/compare_model.py     "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_dds.py       "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_material.py  "<root>" --limit 300
PYTHONPATH=src python3 native/tools/compare_skinning.py  "<root>" --limit 300
PYTHONPATH=src python3 native/tools/compare_animation.py "<root>" --limit 400
PYTHONPATH=src python3 native/tools/compare_cutscene.py  "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_cub.py       "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_assembly.py  "<root>" --limit 10
PYTHONPATH=src python3 native/tools/compare_dialog.py    "<root>"
PYTHONPATH=src python3 native/tools/render_scene.py      "<root>"
PYTHONPATH=src python3 native/tools/scan_dialog.py       "<root>"   # oráculo .dlg
PYTHONPATH=src python3 native/tools/scan_gfx.py          "<root>"   # inventário .gfx (Scaleform)
PYTHONPATH=src python3 native/tools/render_gfx.py        "<root>" mainmenu.gfx menu.png   # 1º quadro
PYTHONPATH=src python3 native/tools/menu_shell.py        "<root>" start.png  # tela inicial montada
PYTHONPATH=src python3 native/tools/check_gfx_shapes.py  "<root>"   # harness das formas
```

O primeiro protótipo executável é o catálogo de conteúdo em
`src/dao_port/content_catalog.py`. Ele lê manifests locais sem executar o
jogo ou instaladores:

```bash
PYTHONPATH=src python3 -m dao_port.content_catalog \
  "/caminho/para/Dragon Age Ultimate Edition" --pretty
```

Use `--enabled-only` para conter apenas itens com `Enabled=1`. Sem essa opção,
o catálogo inclui AddIns e Offers, inclusive ofertas que não possuem o atributo
`Enabled`.

Na instalação analisada, o catálogo encontrou 28 itens, sendo 19 AddIns e 9
Offers, com 19 itens marcados explicitamente como habilitados.

## Princípios do repositório

- Não armazenar o executável original, DLLs proprietárias, assets, saves ou
  dumps de memória.
- Usar a instalação local do usuário como fonte de dados.
- Registrar observações com hash, endereço e evidência da análise.
- Diferenciar claramente fatos observados, inferências e pontos ainda
  desconhecidos.
- Produzir código original e interfaces próprias para o port.

## Ferramentas de análise

- REA 6.9.0
- Ghidra 12.2
- Eclipse Temurin JDK 25.0.5

As ferramentas foram instaladas fora deste repositório, em
`/home/mittermeier/.local/opt`.

## Próximas etapas

1. Skin por ator na cena de área: hoje cada malha é desenhada em bind pose; falta
   aplicar o esqueleto e a paleta de pose por ator (o caminho de GPU skinning já
   existe e está validado no `dao-view`).
2. Props (`placeable`): o `.utp` usa `Appearance = 225`, que não existe em
   `apr_base.gda` (91 linhas) — é preciso achar a tabela de aparência de
   placeables antes de desenhá-los.
3. Cor de cabelo: o cabelo é desenhado com `mml_tPackedTexture` + `mml_tTintMask`
   e sai branco sem o tint do preset `.mop`.
4. Cutscene jogável: nós↔atores, câmera `CURV` e reprodução contínua.
5. Máquina virtual de `.ncs` e o sistema de eventos/quests.
6. Física/colisão (`.phy`/`.opf` → Jolt/Bullet) e pathfinding sobre `NAVI`.
7. IA/combate, áudio, save/load e o restante da UI.
