# Project State

## Estado atual (handoff — leia isto primeiro)

O port joga o começo do jogo: menu real → escolher origem → área com atores
texturizados → andar com nav+colisão → conversar e escolher respostas. Física de
verdade ainda **não** existe; a decisão de usar **Jolt Physics** (MIT) com os nossos
leitores de `.phy`/`.opf`/`.arl` está registrada em
`docs/native/phase-42-fisica-e-estado.md`.

Números deste estado: `ctest` 37/37, `pytest` 425, paridade do VM 253/253.
Quadro por software 1080p com 40 criaturas: 19,6 ms (`draw` 2,8 + `resolve` 15,9).

Comandos (fish):

```fish
set -x ROOT '/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition'
cmake --build native/build
.venv/bin/pytest -q                    # oráculo
ctest --test-dir native/build          # runtime
./native/build/dao-game "$ROOT" --menu native/build/menu/title
```

Verificação sem janela (não abre nada no desktop):

```fish
SDL_VIDEODRIVER=dummy ./native/build/dao-area-view "$ROOT" --area bhn100ar_castle_cousland \
    --limit 40 --offscreen native/build/scratch/check.bmp --width 1920 --height 1080
```

Próximos passos, em ordem:

1. ~~`dao-physics-probe`: despejar `.phy`/`.opf`/`.arl` em JSON e comparar com o
   oráculo (fase 42, etapa 1).~~ **feito** — `dao-physics-probe` +
   `compare_physics_probe.py`, paridade em `lak401d` e `den510c` (fase 42.1).
2. ~~Interface `dao::physics::World` com backend nulo + backend Jolt (etapa 2).~~
   **feito** — Jolt vendido (MIT), backends nulo/Jolt, teste de queda de caixa
   hermético (fase 42.2).
3. ~~Estática da área no Jolt e o teste da caixa em `lak401d` (etapa 3).~~
   **feito** — `dao-physics-drop` solta a caixa no piso de colisão e ela dorme
   a <1 cm do `height_at` do oráculo (fase 42.3). O "piso 1,256 vs 3,83" era
   uma rampa + dois sistemas de coordenadas, já coerente desde a fase 39.2.
4. Controlador de personagem com `CharacterVirtual` (etapa 4) — **feito o
   motor + navegação** (`Character`/`add_character`, cápsula Z-up, testes de
   rampa/parede/borda, e `dao-physics-walk --to` seguindo a rota do nav sobre a
   estática real — fases 42.4/42.5); falta trocar o `WalkGate` do shell por ele.
5. Corpos dinâmicos por ator (etapa 5) — **feito o mecanismo**: `dao-physics-walk
   --push` empurra uma cápsula dinâmica 4,9 m em `lak401d`, teste hermético de
   empurrão (fase 42.6); falta ligar os atores reais lendo o `.phy`.

## Objective

Construir uma reimplementação nativa e multiplataforma de Dragon Age:
Origins Ultimate Edition, inicialmente para Linux x86_64 e depois Windows
x86_64, usando a instalação legítima fornecida pelo usuário apenas como fonte
de referência e dados.

## Requirements

- A instalação original do jogo é estritamente somente leitura; nunca alterar,
  renomear, apagar, substituir ou criar arquivos dentro dela.
- Não distribuir executáveis, DLLs, assets, saves ou dumps proprietários.
- Não executar instaladores DLC como parte do port.
- Manter o código original separado da implementação proprietária.
- Usar REA/Ghidra para fatos de engenharia reversa.
- Validar mudanças com testes e contra a instalação local.
- Preservar compatibilidade com Addins, Offers, DLCs, saves e mods quando o
  runtime for implementado.

## Decisions

- Primeiro alvo: Linux x86_64.
- **Física**: motor pronto, não reescrito. **Jolt Physics (MIT)** como solver, alimentado
  pelos nossos leitores do dado cozido do jogo (`.phy` GFF4 `PHY V0.1` com chunks
  `NXS`/`MESH`, `.opf`, blob `NXUSTREAM` do `.arl`) — nenhum PhysX atual lê essa
  serialização 2.8, então o leitor é nosso de qualquer forma. PhysX 5 (BSD-3) fica
  documentado como alternativa; sua vantagem (GPU/CUDA) não resolve o gargalo medido,
  que é rasterização. Ver `docs/native/phase-42-fisica-e-estado.md`.
- Arquitetura futura: core multiplataforma com backends Linux/Windows.
- REA: 6.9.0; Ghidra: 12.2; Temurin JDK: 25.0.5.
- O launcher e os instaladores Windows não serão portados literalmente.
- Todas as ferramentas de análise e catálogo devem abrir a instalação original
  somente para leitura e produzir saídas fora dela.
- O catálogo de conteúdo será separado do runtime.
- `AddInItem` e `OfferItem` são tipos distintos.
- `State` e `RequiresAuthorization` permanecem metadados; seus significados
  completos ainda não foram provados.
- Containers ERF/RIM são tratados por versão e codificação da assinatura.
- Layouts ERF V2.0, V2.1 e a tabela estrutural V2.2 estão confirmados para
  leitura limitada; payloads protegidos não são interpretados.
- A resolução de recursos aplica camada, `Priority`, idioma, `Enabled` e escopo
  de Addin. Camada + `Priority` empatam em 63,6% das colisões e o desempate
  restante depende da ordem de busca dentro do pacote, ainda não modelada.
  **Atualização (fase 39)**: o engine não usa "prioridade 150" para patches —
  `/patch` é `0x40000000 | número do patch` e `/override` é
  `0x40000000 | (patch + 499)` (xoreos, `dragonage.cpp`/`game.cpp`). Re-medir o
  defeito dos 7.795 nomes contra essa regra antes de mexer na ordenação.
- Fontes externas de engenharia reversa (DAODecomp, xoreos, nwnxee) servem apenas
  como **fatos**: nomes, ids de campo, enums, constantes. Nenhum código é copiado;
  cada leitor é reimplementado e validado contra o install. Ver
  `docs/reverse-engineering/phase-39-oraculos-externos.md` e `THIRD_PARTY.md`.
- **Licença do projeto: GPLv3** (decisão do usuário, fase 39). Isso habilita
  reutilizar código **original** de projetos copyleft (xoreos, nwnxee) com registro
  em `THIRD_PARTY.md`. Código de **decompilação** (DAODecomp, fnv_decomp) continua
  proibido: a GPL/CC0 desses repositórios não alcança o binário do jogo.
  Ressalva (fase 39): a restrição de copiar código vale para **decompilações**
  (DAODecomp, fnv_decomp), cuja licença não alcança o binário do jogo. Código
  original de projeto copyleft (xoreos, nwnxee) é reutilizável **se** o projeto
  adotar GPLv3 — decisão em aberto; hoje o projeto não tem licença.
- Mídia do jogo é **arquivo solto**, não entrada de container: 57 `.bik`,
  2.449 `.fsb`, 2.417 `.fev` no disco (`Addins/*/core/data/movies`,
  `*/module/audio/{sound,vo}`) e **zero** no índice de containers. Falta uma fonte
  de diretório no resolvedor antes de vídeo/voz. Decodificação planejada via
  FFmpeg (LGPL): `binkvideo`/`binkaudio` + demuxer `fsb` verificados na máquina.
- O port é **C++20**; o Python é o oráculo de engenharia reversa e validação e
  não será embutido no runtime.
- A migração para C++ é por camada: containers, GFF3 (`ARE`), GFF4
  (`ARL`/`RML`/`PHY`), `.opf`/`.phy`, índice de recursos, carregador de área e
  só então renderer/loop.
- Payloads de container são lidos em memória; entradas V2.1 comprimidas com
  zlib são infladas, e as V2.2 protegidas continuam opacas até a camada de
  proteção.
- A validação GFF3 compara um digest FNV-1a 64 da árvore inteira por arquivo
  entre o C++ e o Python, além das contagens por lista de objetos.
- GFF V4.0 é lido em duas camadas: estrutura (cabeçalho, templates e
  declarações de campo) e valores; a estrutura é validada por digest antes de
  decodificar listas grandes.
- O limite de profundidade do GFF4 é 64 níveis nos dois leitores. A maior
  profundidade real da instalação é 37 (hierarquias de modelo em
  `modelhierarchies.erf`); o limite é proteção contra ciclos, não limite do
  formato.
- Formatos de PC foram confirmados de forma independente pelo recompilado de
  Xbox 360: GFF4 `PC  ` little-endian com strings UTF-16LE, ERF V2.0/V2.2 com
  assinatura UTF-16 e tabelas 72/76 bytes, V2.2 com criptografia em
  `(flags >> 4) & 0xF` e compressão no bit 29.

## Work State

### Completed

- REA configurada no OpenCode.
- Ghidra 12.2 e JDK 25 instalados e verificados.
- `DAOrigins.exe` identificado e analisado com REA.
- Launcher e instaladores DLC analisados estaticamente.
- Catálogo de Addins/Offers implementado.
- Inventário de headers ERF/RIM implementado.
- Parser limitado de tabelas V2.0/V2.1 implementado.
- Validador de limites e índice de tabelas V2.0/V2.1 implementado.
- Metadados e tabela estrutural V2.2 implementados sem descriptografia.
- Índice de candidatos de recursos implementado com precedência heurística
  explícita para packages/packages_patch/modules/modules_patch/Addins/override.
- Índice real: 225.128 recursos únicos, 309.667 candidatos e 48.337 colisões.
- Caso `abi_gxa.gda`: presente em `DAO_PRC_GIB`, `DAO_PRC_STR` e
  `packages/core_ep1`, todos com o mesmo tamanho descomprimido (47.938). Como
  GIB e STR são campanhas independentes, parece duplicação entre módulos e não
  override; a confirmação exigiria comparar payloads.
- `ExtendedModuleUID` interpretado como módulo estendido, não só dependência.
  Títulos confirmam, ex.: `DAO_PRC_STR_EP1` = "Witchcraft (for Awakening)" com
  `ExtendedModuleUID=DAO_PRC_EP_1`. `Single Player` cobre 16.122 candidatos;
  `DAO_PRC_EP_1`, 36; campanhas independentes ficam sem destino.
- Mapeamento container→AddIn completo: 0 candidatos `addins` sem
  `content_module`.
- Pool de atributos no binário em `0x00AEC700`: `AddInItem` em `0x00AEC7C0`,
  `Priority` em `0x00AEC94C`, `single player` em `0x00AEC95C`,
  `ExtendedModuleName` em `0x00AEC968`, `ExtendedModuleUID` em `0x00AEC97C`.
  Nenhum ponteiro absoluto para `ExtendedModuleUID` foi encontrado; o parser
  provavelmente usa offsets calculados ou um índice próprio.
- `modules/single player/singleplayer.cif` identificado como GFF V4.0 tipo
  `CIF V0.1` (48.136 bytes), com registros `CMPN`, `VARS` e `RIM ` e dados de
  campo a partir de `0x1F0`.
- Layout GFF V4.0 implementado em `src/dao_port/gff4.py`: templates de 16
  bytes, campos de 12, flags `0x8000` lista, `0x4000` struct e `0x2000`
  referência, listas de strings e campos `generic`.
- Labels do `CIF` confirmados pela tabela pública GFF4 e pelo leitor xoreos:
  `RimTreeRootNode` (3290), `RimTreeRimList` (3291), `RimTreeChildList`
  (3292), `RimTreeNodeTag` (3293), `RimTreeNodeResRef` (3294),
  `ScriptVarTable` (17000) e `CampaignCIF*` (17100–17124).
- Modelo de campanha em `src/dao_port/module_config.py`: área de entrada
  `default_start_area`, script `sp_module`, 130 variáveis, 431 nós RIM,
  238 áreas, 152 ambientes únicos e 191 RIMs de layout únicos.
- Cada área aponta para um ambiente em
  `packages/core/env/<ambiente>/<ambiente>.rim` e um layout em
  `modules/single player/data/<layout>.rim`. Resolução real: 0 ambientes
  ausentes, 1 layout ausente (`al_char_stage`, área de debug) e 1 divergência
  de caixa (`Den201d` no CIF, `den201d` no disco).
- Resolução de caminhos precisa ser case-insensitive por componente no Linux.
- Hipótese principal: override escopado por módulo ativo, não global. Precisa
  de confirmação no binário.
- Camadas separadas no índice: `override`, `Addins`, `modules_patch`,
  `modules`, `packages_patch`, `packages` e `other`.
- Não existe diretório `override` na instalação; a camada é suportada para
  futuros mods. Existem patches reais em `modules/single player/patch`,
  `packages/core/patch` e `packages/core_ep1/patch`.
- Relatório de colisões por camada implementado.
- Distribuição de candidatos: packages 139.277, Addins 85.568, modules
  74.177, packages_patch 8.131, modules_patch 1.351, other 1.163.
- Idioma detectado no caminho: 74.528 candidatos localizados; en-us 58.886,
  de-de 4.075, fr-fr 4.053, pl-pl 3.851, ru-ru 3.663.
- 4.153 colisões são apenas variação de idioma; 4.092 desaparecem ao colapsar
  o segmento de idioma, restando 44.184 colisões não relacionadas a idioma.
- `select_for_language` e `--language` implementados como auxiliares de
  seleção, sem afirmar a ordem de fallback do engine.
- `resolve_candidates` implementado: exclui `Enabled=0`, aplica idioma e ordena
  por camada, `Priority` e caminho. Resolução sem idioma: 176.791 recursos com
  um único candidato e 48.337 com dois ou mais. Com `en-us`, 180.168 com um,
  44.198 com dois ou mais, 762 sem candidato e 3.531 vencedores alterados.
- FaceFX: 59.634 candidatos `*.fxe`, todos em `audio/vo/<idioma>/`. `_m.fxe`
  existe em todos os idiomas (en-us 58.886); `_f.fxe` só existe fora de
  en-us (289 nomes, todos com contraparte `_m`). Os 762 recursos sem candidato
  em `en-us` são `_f.fxe` sem variante inglesa, não recursos órfãos.
- Validação real atual: 10.506 tabelas suportadas, 309.667 entradas válidas,
  0 problemas.
- Resumo agregado de `area_resources` sobre as 238 áreas: 152 ambientes, 191
  layouts, 23.758 recursos únicos, 16.513 entradas de ambiente, 17.758 entradas
  de layout, 1.991 RIMs de sala, 2.338 variantes `gpu.rim` e 212 `gpu.rim` sem
  RIM de sala. Execução em menos de 1 s.
- `ARL` mapeado: GFF V4.0 tipo `ARL V4.0`, 13 templates (`AREA`, `SPT `,
  `WIND`, `ATMO`, `CLDS`, `ROOM`, `FBEP`, `FBE `, `SECT`, `SPHY`, `NAVI`,
  `ARPA`, `LSUB`). `AREA` aponta para `ARPA`, que aponta para `NAVI`.
- Leitura seletiva em `gff4.py`: `read_gff4_selected` aceita `include` e
  `skip`, permitindo ler a metadata do `ARL` sem decodificar listas gigantes.
  `read_gff4_bytes`, `read_gff4_selected_bytes` e
  `read_gff4_structure_bytes` permitem analisar payloads em memória, sem
  arquivos temporários.
- 158 `.arl` lidos: 3.431 salas, 157 com grade `NAVI`; maior grade em
  `ost000c` (1.158 × 1.429 = 1.654.782 células). Em `lak100d`, a grade é
  1.012 × 1.062 e uma lista chega a 1.633.930 elementos.
- `.rml` identificado: GFF V4.0 tipo `RML V4.0`, templates `ROOM`, `UPAR`,
  `LMAT`, `MDL `, `SCAT` e `SPT `. O RIM principal do ambiente contém um
  `.rml` por sala/chunk (95 em `lak100d`); cada `MDL ` nomeia o modelo em
  `EnvModelFile`.
- `src/dao_port/resource_container.py` lê uma entrada de ERF/RIM por nome, em
  memória, com limite de tamanho; `src/dao_port/room_layout.py` lê a metadata
  de um `.rml` sem decodificar instâncias de scatter.
- `gff4.locate_list` localiza um bloco de lista sem decodificar elementos;
  `src/dao_port/navigation.py` lê as listas `NAVI` em massa com `array.array`.
  Em `lak100d`, `AreaGridData`, `AreaGridHeight` e `AreaGridRoomID` têm uma
  entrada por célula (1.074.744).
- Cobertura `NAVI`: 157 dos 158 `.arl` têm grade; `den510c` não tem pathfind
  export. Total de 28.423.059 células; maior grade em `ost000c` (1.654.782).
  Todas as listas conferem com `colunas × linhas`. `AreaGridLinkID` está vazia
  em todos os ambientes.
- Resolução dos modelos dos `.rml` pelo índice global: 6.027 RMLs, 129.499
  referências, 8.906 modelos únicos, 9.600 referências vazias. Apenas 113
  nomes únicos (201 referências) não resolvem, em 29 ambientes, principalmente
  sufixos `_ll` e props de DLC.
- Das 608 salas sem RIM próprio: 222 têm RML sem instâncias de modelo, 299
  resolvem todos os modelos e 87 referenciam apenas `_ll` sem recurso. Nenhum
  modelo base (`<sala>.msh`) está ausente.
- RIMs de sala contêm normalmente `.mao`, `.mmh`, `.msh` e `.phy` de um
  modelo. Exemplo: `lak100d_0_1_0.rim` fornece `lak100d_13_0.*`, referenciado
  pelo `.rml` da mesma sala.
- `gpu.rim` contém somente texturas DDS: lightmaps, variantes `_a`/`_a2`/`_v`
  e LODs. `lak100d_0_1_0.gpu.rim` tem 4 DDS; `lak100d.gpu.rim` tem 80 DDS
  (~30,9 MB). Não há geometria nesses containers.
- `.opf` é uma coleção PhysX `NxuStream2` (`NxuPhysicsCollection`,
  `sdkVersion=272`, `nxuVersion=103`) com `NxTriangleMeshDesc`,
  `NxShapeDesc` e grupos. O XML termina em `</NXUSTREAM2>` e é seguido por um
  bloco binário "cooked". `src/dao_port/physics_scene.py` lê somente o XML.
- Cobertura `.opf`: 132 arquivos, 0 erros, 9.176 malhas, 1.464.248 vértices,
  2.506.410 triângulos, 65.896 atores e 98.996 shapes (62.784 caixa, 24.751
  cápsula, 9.176 malha, 2.285 esfera). Todos os atores são estáticos
  (`hasBody=false`). Leitura completa em ~7 s.
- `src/dao_port/collision_scene.py` compõe `globalPose × localPose` e produz um
  `TriangleSoup` em espaço de mundo, com grupos e primitivas. Cada malha é
  instanciada uma vez (9.176 instâncias, 2.506.410 triângulos). Em `lak100d`, a
  caixa de colisão (23,2..528,1, −1,0..528,7, −12,5..103,4) fica contida na
  extensão da grade `NAVI`; isso vale para 116 dos 132 ambientes, e os 16
  restantes têm apenas primitivas.
- `AreaGridHeight / 16` corresponde ao Z em unidades de mundo: nos 116
  ambientes com geometria de triângulos, os limites de Z do `.opf` ficam a
  poucos metros de `min/max(AreaGridHeight)/16` (48 dentro de 1 m).
- `AreaGridData` só assume 1, 9 e 10 na instalação inteira. Em `lak100d`, o
  valor 10 é piso plano, 9 aparece em faixas inclinadas/estreitas e 1 em
  manchas planas; a semântica exata ainda não foi confirmada.
- `.phy` identificado como GFF V4.0 tipo `PHY V0.1`: 10.838 arquivos, 4.532
  com geometria, 6.774 blobs `NXS`/`MESH` e 169.788.434 bytes de blob.
- Layout `NXS MESH` decodificado: `NXS\x01` + `MESH`, versão em +8, flags em
  +12 (8/10/18), escala em +16, vértices em +28, triângulos em +32, vértices
  em +36 (12 bytes) e índices em seguida; largura `u8` até 0x100 vértices,
  `u16` até 0x10000, senão `u32`. Chunks `OPC\x01`/`HBM\x01` são ignorados.
- `src/dao_port/phy_scene.py` lê os 10.838 `.phy` sem erros: 7.839 shapes
  (6.774 malha, 958 cápsula, 106 caixa, 1 esfera), 8.510.158 triângulos e
  4.942.697 vértices. `6240` é `SHAPE_PARAMETER` (0,0 em malhas, 0,0017..0,02
  em primitivas) e não é escala geométrica; `6076` é escala de build do PhysX
  e também não é aplicada.
- `src/dao_port/model_collision.py` compõe
  `T(room) . R(room) . T(model) . R(model) . S(model) . T(shape) . R(shape)`
  e coloca malhas e primitivas em espaço de mundo.
- Colocação validada contra o `.opf`: 584/584 atores-modelo com erro 0,0 em
  translação e rotação; 954/954 malhas com vértices idênticos (erro máximo
  3,05e-05); pontos brutos `.phy` = `.opf` byte a byte. O `.phy` é
  autocontido e compor `.phy` + `.rml` equivale a `globalPose ∘ localPose`.
- `src/dao_port/area_collision.py` junta a estática do `.opf` e os `.phy` de
  todos os modelos da área em um `TriangleSoup` de mundo; triângulos do `.opf`
  mantêm o grupo, modelos recebem `MODEL_GROUP = -2`. Modelos compartilhados
  são resolvidos pelo índice global (`packages/core/data/modelhierarchies.erf`)
  como fallback do índice local do ambiente.
- Em `lak100d`: 95 layouts, 1.684 entradas de modelo (383 sem arquivo), 1.301
  instâncias, 218 modelos, 67.333 triângulos estáticos + 130.738 dos modelos =
  198.071, 1.588 primitivas e 147 instâncias com `.phy` vazio; 0 modelos sem
  `.phy`. Em `den510c` (sem `NAVI` e sem `.opf`): 2.009 instâncias, 610
  modelos, 159.310 triângulos e 2.183 primitivas, sem erro.
- Validação de `area_collision` nos 158 ambientes: 0 falhas, 129.292
  instâncias, 32.919 com `.phy` vazio, 8.701.512 triângulos somados, 145.082
  primitivas e 124 nomes de modelo sem `.phy` (quase todos `_ll`), em 847 s
  incluindo o índice global.
- Precedência `.phy`: os 6.195 candidatos de `packages/core/env` não
  compartilham nome com nenhum `modelhierarchies.erf`; as 1.688 colisões de
  nome `.phy` são entre modelhierarchies de módulos/DLCs. A ordem
  local-primeiro não altera nenhum resultado no core.
- `src/dao_port/area_scene.py` carrega uma área como `AreaScene`: metadata do
  `ARL`, grade `NAVI`, `.rml` das salas e colisão da área. Aceita nome de
  ambiente, diretório, `.arl` ou `.opf`; navegação e colisão são opcionais.
- Em `lak100d` o carregador retorna 95 salas, 1.684 instâncias, 1.012 × 1.062
  células e 198.071 triângulos; em `den510c`, 513 salas, 2.116 instâncias e
  `navigation=null` (área sem pathfind, aceita).
- `src/dao_port/resource_manager.py` é a busca voltada ao runtime: normaliza o
  nome, aplica camada, `Priority`, idioma, `Enabled` e escopo de Addin, e lê o
  payload vencedor do container em memória. Expõe `Resolution`, `resolve`,
  `path`, `read`, `read_resolution`, `list_extension` e a CLI
  `dao-resource-manager`.
- Validação na instalação: 225.128 nomes, 48.337 com mais de um container,
  30.767 empatados em camada + `Priority` (63,6% das colisões) e 17.570
  decididos por camada/`Priority`. Os empates são internos: 15.698 em
  `packages/core` (ex.: `anims.erf` contra `abilities/bearform.rim`), 7.240
  dentro do mesmo Addin (texture packs `high`/`medium`, `core` contra
  `module`), 6.854 em `modules`, 656 em `modules_patch`. Nenhum empate é entre
  Addins diferentes.
- Sem escopo de Addin, `abi_gxa.gda` e `ace_arch01_0.phy` resolvem para
  `Addins/dao_prc_gib`; com `--addin dao_prc_cp_1` resolvem para
  `packages/core_ep1/data`. Os 19.090 nomes `.phy` do índice e os 3.488
  `.gda` foram lidos sem erro.
- `DAOrigins.exe` está protegido pelo invólucro de DRM da Steam: `.text`
  (7,18 MB) tem entropia 7,997 por bloco de 64 KB, o entry point RVA
  `0x009ED2EE` fica em `.bind`, e o stub copia 776 bytes de `0x00DEEAEC` para
  a pilha com `rep movsd` antes de decifrar. Os imports seguem intactos
  (d3d9, PhysXLoader, SpeedTreeRT, umbra, binkw32, fmodex...), o que exclui
  packer clássico. Ghidra recupera só 120 procedimentos em `.text`.
- `src/dao_port/runtime.py` é o esqueleto do runtime: mantém raiz,
  `ResourceManager` e carregador de área no mesmo objeto, monta o índice uma
  única vez, registra tempos por etapa e expõe a CLI `dao-runtime`.
- Validação real do runtime: índice com 225.128 nomes em 22,9 s; `lak100d` em
  8,5 s (95 salas, 1.684 instâncias, 1.074.744 células, 198.071 triângulos) e
  `den510c` em 8,4 s (513 salas, 2.116 instâncias, 159.310 triângulos), ambos
  reutilizando o mesmo índice. Área sem colisão carrega em 0,17 s.
- `src/dao_port/index_cache.py` persiste o índice em JSON gzip fora da
  instalação (`$DAO_PORT_CACHE`, `$XDG_CACHE_HOME/dao-port` ou
  `~/.cache/dao-port`), com gravação atômica, poda para três caches e
  invalidação por impressão digital (nome, tamanho e mtime de cada arquivo).
  Na instalação real: 3,3 MB para 309.667 candidatos, 21,5 s de build contra
  1,6 s de cache.
- `Runtime.load_campaign` lê o `singleplayer.cif` (238 áreas, 0,01 s) e
  `Runtime.load_area_by_name` resolve nome de área para diretório de ambiente
  via `locate_area_files`. A CLI ganhou `--campaign`/`--cif`.
- A relação área→ambiente é muitos-para-um: `lak100d` serve quatro áreas
  (`arl100ar_redcliffe_village`, `zz_redcliffe_day_cutscene`,
  `cli100ar_redcliffe_village`, `epi200ar_players_funeral`). O RIM de layout
  não tem `.rml`; salas e instâncias vêm do RIM do ambiente.
- `src/dao_port/gff3.py` lê GFF V3.2 (`ARE `, `V3.2`): cabeçalho de 56 bytes,
  tabelas de struct/field/label, blob de field data e índices de field/list.
  Em GFF3, `DataOrDataOffset` é índice direto da tabela de fields quando o
  struct tem um campo; com mais de um campo é offset em bytes na tabela de
  field-indices. Offset de lista e contagens de field-index/list-index no
  cabeçalho são em bytes. A leitura inicial dos templates revelou e corrigiu
  a hipótese anterior de que todos os offsets de struct eram bytes. Strings usam
  prefixo de comprimento: `CEXOSTRING` = `u32` + bytes, `RESREF` = `u8` +
  bytes, `CEXOLOCSTRING` = `total_size`/`string_ref`/`count` + entradas
  `(language, length, bytes)`, sem NUL.
- `src/dao_port/area_objects.py` lê o `.are` do RIM de layout e expõe
  metadados (`Tag`, `Layout`, `MusicPreset`, `NoTeleport`, `North`),
  variáveis e objetos com posição, orientação, `TemplateResRef`, `Tag` e
  campos específicos (`RoomID1`, `Sound`, `Group`). CLI `dao-area-objects`.
- Validação dos `.are` sob `modules/`: 605 arquivos em 194 containers, 71.706
  objetos (17.869 criaturas, 16.004 placeables, 9.910 triggers, 12.988
  waypoints, 11.912 sons, 3.023 stages), 151 layouts distintos e 0 erros em
  12,5 s.
- `Runtime.load_area_objects` resolve o `.are` pelo RIM de layout devolvido
  por `locate_area_files`; a CLI `--objects` inclui o resumo na saída.
- Amostra de 12 áreas do `singleplayer.cif` carregou sem erro, todas com
  navegação e objetos. Três com colisão: `bhm100ar_tower_level_1` (1.882
  triângulos, 7,5 s), `ran240ar_forest_ds_2` (55.932, 0,5 s) e
  `lot100ar_lothering` (119.028, 11,1 s). `brc501d` e `hrt000d` não têm
  `.opf`; a colisão vem só dos `.phy` e o runtime avisa sem falhar.
- Núcleo nativo C++20 iniciado em `native/`: leitor de containers ERF/RIM
  V2.0/V2.1/V2.2 (`native/src/content/container.cpp`), scanner
  `dao-container-scan` e 9 testes nativos.
- Validação nativa contra a instalação: 10.506 containers, 309.667 entradas
  (V2.0 10.142/263.011; V2.1 18/730; V2.2 346/45.926), 0 erros em 0,65 s.
  Nomes, offsets e tamanhos foram comparados linha a linha com o Python em
  amostras das três versões, sem diferenças.
- Leitor GFF V3.2 nativo (`native/src/gff3/gff3.cpp`) com structs, fields,
  labels, locstrings, listas e todos os tipos escalares; semântica de label
  repetido igual ao Python. Structs de um campo usam índice direto na tabela
  de fields; structs com vários campos usam offset em bytes na tabela de
  field-indices, conforme a tabela 3.3 do formato GFF BioWare. A implementação
  anterior aplicava o segundo caso a todos e rejeitava offsets válidos como 37.
- Leitura de payload por entrada com inflate zlib para RIMs V2.1 comprimidos.
  Entradas V2.2 de `designerareas.erf` continuam opacas (payload protegido).
- `dao-area-scan` lê 680 `.are` (10.506 containers) e encontra 81.220 objetos;
  `modules/` reproduz os 605 arquivos e 71.706 objetos da validação anterior.
- Digest FNV-1a por arquivo comparado com o oráculo Python nos 680 `.are`,
  incluindo structs aninhadas, listas e locstrings: saída idêntica.
- Correção GFF3 validada após o caso de campo único: os 680 `.are` legíveis
  continuam com digests idênticos entre C++ e Python; os 52 erros continuam
  apenas os `.are` protegidos V2.2. A leitura Python também decodificou 6.399
  templates vencedores `.utc`/`.utp`/`.utt`/`.utm`; 868 vencedores V2.2 foram
  mantidos opacos (420 UTC, 347 UTP, 95 UTT, 6 UTM). Os templates mostram
  `LocName` como locstring, não um campo genérico `LocalizedName`.
- Leitor da estrutura GFF V4.0 (`CIF`/`ARL`/`RML`/`PHY`) com cabeçalho,
  templates, declarações de campo, labels big-endian e flags.
- `dao-gff4-scan` lê 29.767 arquivos (451.275 templates, 3.040.932 campos),
  ignora 2.359 entradas que não são GFF4 e não tem erros; o digest por arquivo
  é idêntico ao oráculo Python nos 29.767 arquivos.
- Decodificador de valores GFF V4.0 nativo (`Value4`, `FieldValue4`,
  `Struct4`, `GFF4File`) com escalares, strings UTF-16/ASCII, talk strings,
  vetores, matrizes, referências, listas e `generic` inline/lista/referência.
- `dao-gff4-values` lê 29.767 arquivos, 1.547.144 structs e 6.784.384 campos,
  ignora 2.359 entradas e não tem erros em 20,5 s. O digest FNV-1a por arquivo
  é idêntico ao oráculo Python em todos os 29.767 arquivos.
- O limite de profundidade GFF4 passou de 32 para 64. Os 50 `.phy` de
  `packages/core/data/modelhierarchies.erf` e
  `packages/core_ep1/data/modelhierarchies.erf` falhavam igualmente no Python
  e no C++ (`generic nesting exceeds the depth limit`); a maior profundidade
  medida é 37 (`c_mtenclea_0.phy`). Com 64, os 50 passam e a varredura fica
  sem erros.
- Fatos do recompilado de Xbox 360 registrados em
  `docs/reverse-engineering/phase-9-xbox360-recomp.md`: formatos de PC
  (GFF4/ERF/CURV/malha/modelo/DDS), comportamento do engine (lookup por label
  com defaults, `override` listável, flag de occlusion queries, intervalo de
  apresentação, tabela de opções) e o que não se aplica ao port.
- Todos os 346 containers V2.2 da instalação têm flags `0x21`: criptografia
  `2`, sem compressão. Ficam sob `Addins/` e explicam os 52 `.are` opacos como
  conteúdo de DLC criptografado, não zlib.
- Camada de física nativa em `native/src/physics/`: parser XML mínimo
  (`native/src/xml/xml.cpp`), matemática de pose (`pose.cpp`, pose 3x4
  row-major, quaternion `(x,y,z,w)` normalizado), leitor `.phy`
  (`phy_scene.cpp`, GFF4 `PHY V0.1` + `NXS MESH`) e leitor/conversor `.opf`
  (`opf_scene.cpp`, `NxuStream2`, atores, shapes e `TriangleSoup` de mundo).
- `dao-phy-scan` lê 19.451 `.phy` legíveis, ignora 2.359 entradas V2.2, não tem
  erros e decodifica 34.838 shapes, 7.398 malhas, 4.972.258 vértices e
  8.555.202 triângulos em 20,8 s. O digest FNV-1a por arquivo, incluindo
  vértices e índices das malhas, é idêntico ao oráculo Python.
- `dao-opf-scan` lê 132 `.opf`, não tem erros e produz 9.176 malhas, 1.464.248
  vértices, 2.506.410 triângulos, 65.896 atores e 2.506.410 triângulos
  instanciados em 4,0 s. Contagens, limites do soup e digest são idênticos ao
  oráculo Python.
- Dimensões de primitivas `.opf` são arredondadas por `float` (array `f` do
  Python) para casar o digest de colisão.
- Leitor de room layout `RML V4.0` em `native/src/world/room_layout.cpp`:
  posição/orientação da sala, lista `MDL` com modelo, escala, posição,
  orientação, bounds, `instance_id`, animação padrão e blend tree, além de fog
  e `scatter_prototype`/`scatter_msi_data`.
- `dao-rml-scan` lê 9.870 `.rml` de 216 containers, com 226.710 modelos e
  0 erros em 1,4 s. O digest FNV-1a por layout é idêntico ao oráculo Python nos
  9.870 arquivos.
- Catálogo nativo de conteúdo em `native/src/content/catalog.cpp`: lê os
  manifestos de `Addins` e `Offers` com o parser XML do núcleo, extrai
  `AddInItem`/`OfferItem` (UID, nome, módulo estendido, prioridade, `Enabled`,
  `State`, autorização, apresentação, formato, `BioWare`, título e
  dependências) e produz ordem dependência-primeiro. Na instalação são 28 itens
  (19 Addins, 9 Offers, 19 habilitados), 0 erros e 0 avisos.
- Índice nativo de recursos em `native/src/content/resource_index.cpp`: 225.128
  nomes, 309.667 candidatos e 48.337 colisões em 0,5 s, com as mesmas camadas,
  precedências, idiomas e metadados de Addin do oráculo Python. As 309.667
  linhas foram comparadas linha a linha e são **idênticas**.
- Resolução nativa (`candidate_is_loadable`, `resolve_candidates`,
  `select_for_language`) aplica `Enabled`, idioma e a ordem
  precedência → `Priority` → caminho.
- Leitor nativo de layout de área em `native/src/world/area_layout.cpp`:
  `ARL V4.0`, `AREA` (id, nome, layout, ponto inicial, skydome, vento, centro,
  minimapa, corte, subconjunto de luz, chunk) e lista `ROOM` (id, arquivo,
  bounds). O `include` limita só o topo; o `skip` remove as listas volumosas de
  navegação em qualquer profundidade.
- Leitor nativo de navegação em `native/src/world/navigation.cpp`: localiza
  `AREA_PATHFIND_EXPORT`/`ARPA_AREA_GRID` e lê `NAVI` com `locate_list`,
  guardando `data` (`u8`), `height` (`i16`), `room_id` (`i8`), `link` (`u8`) e
  `link_id` (ausente nas áreas amostradas) como `TypedArray` de bytes
  little-endian. O limite é 4.000.000 de células; `HEIGHT_SCALE = 16`.
- `dao-area-layout-scan` lê 216 `.arl`, 5.465 salas e 35.830.775 células em
  1,3 s, sem erros. As 216 linhas, incluindo contagens, faixas e o digest
  FNV-1a de cada árvore, são **idênticas** ao oráculo Python.
- Colisão nativa de modelo em `native/src/world/model_collision.cpp`: posa cada
  `PhyScene` pelo `RML` (`T(sala)·R(sala)·T(modelo)·R(modelo)·S(modelo)` e a
  pose local de cada forma), transforma os vértices para `float`, calcula
  bounds e localiza `<modelo>.phy` no container do `RML` e nos `.rim` irmãos,
  sem `.gpu.rim`, comparando nomes sem caixa.
- Colisão nativa de área em `native/src/world/area_collision.cpp`: indexa os
  `.phy` locais (primeiro vence), resolve modelos ausentes pelo índice global,
  registra `.phy` ausente/ilegível em `missing`, une o `.opf` estático (grupo
  original) às malhas de modelo (`kModelGroup = -2`) e recalcula os bounds. O
  índice de recursos é resolvido com a raiz canônica e pode ser reaproveitado.
- `dao-area-collision-scan` lê 216 `.arl`, 176.574 instâncias e 12.469.031
  triângulos em 92 s, 0 erros. A varredura completa das 216 áreas, incluindo
  todos os digests de soup, instâncias e resolução de containers, é
  **idêntica** ao oráculo Python (comparação após ordenação `LC_ALL=C`).
- Gerenciador de recursos nativo em `native/src/content/resource_manager.cpp`:
  normaliza o índice sem caixa, aplica escopo de Addins, precedência de camada,
  `Priority`, idioma e `Enabled`, devolve candidatos na ordem do oráculo,
  detecta ambiguidade/empate, lê os bytes armazenados do vencedor e lista nomes
  por extensão. Comparação idêntica ao Python para nomes em `packages`, módulos
  e Addins, com `--read`, `--list-ext utc` (3.456 nomes), idioma +
  `--include-disabled` e escopo de Addin ativo/ausente.
- Carregador de cena de área nativo em `native/src/world/area_scene.cpp`:
  resolve nome/diretório/`.arl`/`.opf`, valida `.arl` e `<env>.rim`, lê layout,
  navegação opcional (ausência vira aviso), salas e colisão opcional com índice
  compartilhado. As áreas `arena`, `lak100d` e `brc000d`, incluindo a lista de
  salas, são **idênticas** ao oráculo Python.
- Objetos de área nativos em `native/src/world/area_objects.cpp`: leem o
  `ARE V3.2` e extraem as seis listas de objetos na ordem do oráculo
  (criatura, placeable, trigger, waypoint, som, stage), posição/orientação,
  `Active`, `RoomID1`, `Group`, `Sound`, metadados e a `VarTable` com o valor
  GFF3 cru. Zero e `-0.0` são normalizados para `+0.0`, como no Python. O
  leitor infla entradas zlib; a varredura lê 680 `.are`, 81.220 objetos e
  31.280 variáveis, com 52 erros de DLC V2.2 criptografado, e é **idêntica** ao
  comparador Python.
- Configuração de campanha nativa em `native/src/content/campaign.cpp`: lê o
  `CIF V0.1`, monta a árvore de RIMs em pré-ordem (nome repetido vence o
  último), variáveis de script com valor GFF4 cru, entrada, nomes/descrições
  localizados e pacotes. Resolve caminhos sem caixa (`resolve_path_ci`),
  localiza os RIMs de uma área e valida ambiente/layout contra a instalação.
  Os 28 CIFs da instalação (27 de Addins/Offers e `singleplayer.cif`) foram
  comparados em campanha, sumário e validação: **84 verificações, 0 falhas**.
- Runtime shell nativo em `native/src/runtime/runtime.cpp`: possui raiz
  canônica, `ResourceManager` (índice compartilhado com a colisão), campanha e
  carregador de área; mede cada etapa e registra INFO/DEBUG em `stderr`. O JSON
  de configuração, cena de área e objetos segue o oráculo, e o `describe()` é
  serializado depois das áreas, como no Python. Cinco cenários (descrição,
  navegação/salas, campanha/objetos, colisão e idioma/Addin) são **idênticos**
  ao oráculo.
- Talk tables nativas em `native/src/content/talk_table.cpp`: leem `TLK V0.2`
  (GFF4) com o template `STRN`, preservam a ordem e o texto como armazenado
  (incluindo NULs), tratam `0xFFFFFFFF` como referência vazia e resolvem
  duplicatas pelo último valor. O digest FNV-1a 64 cobre `(id, UTF-8 text)`.
  Os 811 `.tlk` da instalação (557.037 entradas) foram comparados com o
  oráculo: **820 verificações, 0 falhas**. O `singleplayer_en-us.tlk` tem
  194.753 entradas, 146.066 ids únicos e digest `e5278de08f6ccc98`.
- Templates de objetos nativos em `native/src/world/area_templates.cpp`:
  leem GFF3 `.utc`/`.utp`/`.utt`/`.utm`, preservam a árvore inteira e projetam
  `TemplateResRef`, `Tag`, locstrings `LocName`/`Description`, conversa,
  `DialogResRef` e `EventScript`. `LocName` é a label real (não
  `LocalizedName`); o reader não escolhe idioma nem inventa fallback de
  resref. A varredura compara **6.399 árvores** (digest completo) com Python,
  **0 diferenças**; 868 vencedores V2.2 ficam opacos (420 UTC, 347 UTP, 95 UTT,
  6 UTM), sem tentativa de descriptografia. Quatro projeções (uma por tipo)
  também coincidem. `read_entry_payload` Python agora infla zlib reconhecido e
  é usado tanto pelos templates quanto pelo leitor de `.are`.
- Runtime: `--templates` opt-in junta `.utc`/`.utp`/`.utt` a cada objeto
  correspondente do `.are`, preservando um binding por índice e catálogo
  deduplicado. Ausente, protegido V2.2 e tipo sem mapping têm estados distintos;
  containers ambíguos/empatados permanecem marcados. Em Redcliffe: 346 bindings,
  222 resolvidos, 22 triggers sem resref, 102 tipos não cobertos e 102 templates
  únicos; 76 catálogos têm empate/ambiguidade heurística.
- Talk table sets e locstrings em `native/src/content/talk_table_set.cpp`: selecionam
  tabelas por pacotes da campanha, módulo ativo e Addins habilitados, com idioma
  exato e variante `_f` separada; Offers só entram por pedido explícito. Ids
  repetidos com texto idêntico agregam fontes; textos diferentes viram `conflict`
  sem vencedor assumido. `--resolve-locstrings` liga `LocName`/`Description` dos
  templates a esse conjunto e `--offer` inclui um Offer. Dos 5.532 refs de
  `LocName`, 5.521 resolvem no conjunto padrão; 10 são de Offers e 1 (id 458760)
  não existe em nenhum `.tlk` inglês. Em Redcliffe, 97 `LocName` e 48
  `Description` resolvem.
- Referências de conversa/script em `native/src/world/area_templates.cpp`:
  `DialogResRef`/`Conversation` apontam para `.dlg` e `EventScript` para `.ncs`,
  apenas como existência. Cada template resolvido carrega `resolved`,
  `not_found`, `protected_v22` ou `missing_resref`, com container e flags
  `ambiguous`/`tied`. A associação é empírica: 916/918 refs de script e
  1.497/1.520 usos de diálogo casam; não há `.nss`-only e nenhum payload é lido
  ou executado. `--template-references` expõe isso no runtime sem alterar a
  saída padrão. O comparador agora cobre oito cenários, incluindo
  `campaign-references`: **8 checks, 0 falhas**.
- Correção GFF4: listas de structs com flag de referência (`0x2000`) usam uma
  única indireção (o campo aponta para o bloco com contagem; cada elemento é um
  ponteiro relativo para a struct). Python (`_struct_field`, `locate_list`) e
  C++ (`struct_field`, caminho de listas escalares, `locate_list`) tratavam como
  duas indireções, o que esvaziava os chunks de `.msh` e estourava leituras em
  `blk_*`. Listas genéricas por referência (`0xA000`) já estavam certas; `.phy`
  `6077` e `.mmh` `6999` não mudaram.
- Leitor de malhas `MESH V0.1` em `src/dao_port/mesh.py` e
  `native/src/world/mesh.cpp` (`native/include/dao/world/mesh.hpp`): topo
  `2`/`8021`/`8022`/`8023`/`8032`/`8033`; chunk `chnk` com `8000` stride,
  `8001`/`8008` contagem de vértices, `8002` contagem de índices, `8006`
  deslocamento de vértice em bytes (alinhado a 16), `8009` início de índice em
  elementos, `8020` bounds, `8025` declaração Direct3D 9 e `8034` largura do
  índice (`1` = 16 bits). Tipos de PC observados: `2` float3, `15` float16_2 e
  `16` float16_4; usos posição/normal/texcoord/tangente/binormal/cor; strides
  40/24/28/8. Buffers são preenchidos até o próximo múltiplo de 16. Índices são
  locais ao chunk. `CURV` **não** está em `.msh`: fica em `.cut` (`CUT V1.0`,
  `5350`/`5351`/`5352`, `VERT` `5370`/`5371`, `TRAN` `5380`/`5381`/`5382`,
  `n_tran = n_vert − 1`, tipos 0/1/2). Ferramenta `dao-mesh` (arquivo,
  `--resource`, `--scan`) e comparador `native/tools/compare_meshes.py`.
  Varredura real: 800 malhas, 0 erros, 0 índices fora de faixa, 0 bounds
  divergentes; 1.500 malhas com 132 multi-chunk válidas (até 414 chunks);
  amostra de 300 digests idênticos entre Python e C++.
- Primeira cena renderizada (`.mao`/`.dds`/`.mmh` + `dao-view`): leitores de
  material (`.mao` XML), textura (`.dds`, DXT1/3/5 + descomprimido 16/32 bits,
  decodificação validada byte a byte contra o Pillow) e hierarquia de modelo
  (`.mmh`, ligando sub-malha a material via `mshh` `6000`/`6001`) em
  `src/dao_port/{material,dds,model}.py` e `native/src/{world/material.cpp,
  world/model.cpp,render/dds.cpp}`. `build_render_model` decodifica vértices
  (float16→float32 IEEE exata) e índices. Renderizador `dao-view` (SDL2,
  z-buffer em software) carrega o modelo, material e textura e grava BMP
  (`--offscreen`) ou abre janela; o runtime continua headless. Comparadores
  `compare_{dds,material,model}.py`: 200 texturas, 300 materiais e 200
  modelos idênticos, 0 falhas. Cena real `plc_dwarfcrown` (2.830 vértices,
  2.172 triângulos, difuso DXT5) renderizada; renderização de referência
  `native/tests/data/plc_dwarfcrown_256.bmp` e verificador headless
  `native/tools/render_scene.py` (compara byte a byte, sai 0 só em igualdade).
  `docs/native/phase-19-first-scene.md`.
- Composição de cena no `dao-view`: `--model` é repetível; cada modelo é
  carregado com seu material/textura, normalizado para altura unitária e
  alinhado lado a lado num único `Scene` (câmera e z-buffer compartilhados),
  permitindo renderizar vários assets juntos. O caminho de modelo único não
  muda e o render de referência `plc_dwarfcrown_256.bmp` continua idêntico.
  Ex.: `dao-view <root> --model c_chickena_0 --model c_doga_0 --model plc_dwarfcrown`.
- Esqueleto e skinning (`.mmh`): leitor da árvore de nós (`node` `6000`/`6254`,
  `trsl` `6047`, `rota` `6048`, pai por travessia depth-first) e dos pesos/índices
  de osso por vértice (`blend_weight` usage 1 float16_4, `blend_indices` usage 2
  short4) em `src/dao_port/model.py` e `native/src/world/model.cpp`. Correção de
  ligação: chunk liga ao `mshh` por `6006` (nome de sub-mesh), não `6000` (grupo
  de malha) — bug que quebrava material/palette em modelos multi-sub-mesh como
  `c_dog_0`. `ModelSubmesh` ganha `name`/`group`/`material`/`suffix`/`bone_palette`;
  `read_skin_data` extrai índices brutos que indexam a palette (`6255`). Observação:
  `c_chicken` tem 17 ossos mas 15 nós; ossos `4`/`8` (dedos) só existem na
  palette. Ferramenta `dao-skeleton` e comparador `compare_skeleton.py` (200
  modelos, 0 falhas). `docs/native/phase-20-skinning.md`.
- Deformação por skinning (linear blend): `src/dao_port/skinning.py` e
  `native/src/world/skinning.cpp` compõem a pose de bind por nó
  (`world = parent · local`), calculam `pose_world · inverse(bind_world)` por
  osso e deformam `v' = Σ wᵢ · Mᵢ · v` (double → float32, reusando
  `physics::Pose`). Ossos sem nó herdam o osso de menor índice com nó
  (`4→3`, `8→7` no `c_chicken`), validado pela simetria dos vértices sobre os
  ossos. Na bind a deformação reproduz a malha (erro máx. `2e-4`). Comparador
  `compare_skinning.py` (digest FNV-1a64 de nomes, contagens e posições
  deformadas em bind + pose de demo): 300 modelos, 0 falhas. `dao-view` ganha
  `--pose bind|demo`. `docs/native/phase-20-skinning.md`.
- Animação (`.ani`, GFF4 `ANI V0.1`): `src/dao_port/animation.py` e
  `native/src/world/animation.cpp` leem os canais por osso (rotação/translação),
  decodificam o quaternion comprimido de 32 bits ("menor de três": 3×10 bits,
  componente omitida reconstruída por norma; `f(k)=(k-512)·√0.5/512`) e amostram
  poses ao longo do tempo (lerp/nlerp; tempo = `uint16`/65535 · duração). Nós
  sem canal mantêm o bind; o nome do canal casa o nó sem diferenciar caixa.
  Comparador `compare_animation.py` (digest de nome, duração e cada quadro): 400
  clipes, 0 falhas de *bytes*. **Porém** a checagem visual mostrou que a
  reconstrução escolhe o ramo errado em alguns quadros (ex.: `neck01` salta ~180°
  entre keyframes vizinhos), então a pose animada ainda fica garbled — item
  aberto (sinal/ramo da componente omitida). `dao-view --anim/--time` já compõe
  as poses locais em mundiais e deforma as normais, mas não deve ser tido como
  pose válida até resolver o sinal. Rigs humanoides usam quaternion de **64
  bits** (`kind=4`, `uint64`), também não decodificado. `docs/native/phase-22-animation.md`.
- Correção GFF3: `DataOrDataOffset` de structs com `FieldCount == 1` é índice
  direto da tabela de fields; somente structs com vários campos apontam por
  offset em bytes para field-indices (GFF BioWare, tabela 3.3). Os parsers
  Python/C++ rejeitavam casos válidos como offset 37 antes desta correção. Os
  680 `.are` continuam com digests idênticos após a mudança.
- Suíte de testes: 220 testes Python + suíte nativa (22 executáveis: container,
  GFF3, GFF4, valores GFF4, física, room layout, conteúdo/índice, layout de
  área/navegação, colisão, cena de área/gerenciador de recursos, objetos de
  área, templates, campanha, runtime, talk table, talk table set, malhas,
  DDS, material, modelo, skinning e animação)
  passando. A suíte cobre catálogo,
  containers, payload, índice, GFF4, campanha, recursos de área, layout de área,
  layout de sala, navegação, física, colisão, `.phy`, colocação de modelo,
  colisão de área, carregador de área, gerenciador de recursos, cache do
  índice, runtime, campanha, GFF3, objetos de área, containers nativos, GFF3
  nativo, estrutura GFF4 nativa, valores GFF4 nativos, física nativa, room
  layout nativo, catálogo/índice nativos, layout de área/navegação nativos,
  colisão de modelo/área nativa, cena de área/gerenciador de recursos nativos,
  campanha nativa, runtime nativo, talk table, templates, talk table set,
  referências de template e malhas nativas.
- Commits locais:
  - `7257d16 Add content catalog prototype and REA findings`
  - `ff0a157 Add resource container header inventory`
  - `6ba3fb4 Parse confirmed ERF V2.0 and V2.1 tables`
  - `9469b3e Record project state and V2.2 investigation`
  - `2e90db4 Validate ERF and RIM entry tables`
  - `ba27951 Parse ERF V2.2 metadata and tables`
  - `3eeed5b Build metadata-only resource index`
  - `1593dfb Correlate resource index with Addin metadata`
  - `b3fc7b4 Separate patch resource precedence layers`
  - `aed405c Report resource layer collisions`
  - `8bb48a4 Checkpoint current project state`
  - `1dc8a9a Detect language-scoped resource candidates`
  - `c88303a Add heuristic candidate resolution`
  - `6c36beb Map resources to target content modules`
  - `c1f91fb Document manifest string pool and GFF module config`
  - `25627b7 Parse GFF4 campaign configuration and validate area RIMs`
  - `9dd182a Map area layout metadata and environment resources`
  - `0dcd708 Read room layouts and container payloads in memory`
  - `5e41486 Read ARL navigation grids in bulk`
  - `a0f6ac9 Read PhysX opf collision scenes`
  - `1542f0c Convert opf collision scenes to world triangles`
  - `40b35fe Read phy model collision and place it in world space`
  - `47a5e94 Merge opf and phy collision for whole areas`
  - `af322df Quiet per-model warnings in area collision`
  - `f6e1ea7 Record campaign-wide collision validation`
  - `bb30b9c Record phy name precedence evidence`
  - `ebc26d8 Record bounded ARL literal search`
  - `08c8da7 Add runtime-facing area scene loader`
  - `f2f06c1 Read area objects from GFF3 ARE files`
  - `94f3d4b Record area object work in project state`
  - `342f734 Record runtime sample across campaign areas`
  - `7e73f29 Start native C++20 core with ERF/RIM container reader`
  - `0e20172 Port GFF V3.2 ARE reader to the native core`
  - `068b196 Add GFF V4.0 structural reader to the native core`
  - `2e3be3f Decode GFF V4.0 values in the native core`
  - `6e2a687 Port PhysX .phy and .opf collision to the native core`
  - `b1d2629 Port room layout RML reading to the native core`
  - `4959bc8 Port content catalog and resource index to the native core`
  - `1881169 Port ARL area layout and navigation to the native core`
  - `ca28cd0 Port area collision, area scenes and resource manager to native core`
  - `1b531d8 Port area object extraction to the native core`
  - `807b1d1 Port CIF campaign configuration to the native core`
  - `7a91854 Port the runtime shell to the native core`
  - `ca004a4 Port talk table reading to the native core`
  - `a090a57 Fix single-field GFF3 struct offsets`
  - `77158fc Record GFF3 singleton offset correction`
  - `5580c4e Port area object template reading to native core`
  - `d028381 Record area template validation in project state`
  - `6f2f083 Expose resolved object templates in the runtime`
  - `ccd8019 Record runtime template binding validation`
  - `f953d4f Resolve template locstrings from talk table sets`
  - `2c10ad0 Record talk table set validation`
  - `6c6b661 Resolve template conversation and script references`
  - `fa8d340 Record template reference validation`

- Diálogos (`.dlg`, GFF V4.0): oracle Python `src/dao_port/dialog.py` lê nome,
  raízes e o grafo de linhas (falante, ouvinte, `strref`, links, 5 flags,
  encenação `.dlb`/`.stg`/ACTR e mapa `IMAP`) sem interpretar curvas nem
  condições. Varredura `scan_dialog.py`: 1.754 arquivos, 124.925 linhas, 707 com
  encenação, 36850 linhas com IMAP, 0 falhas de invariante, 81 V2.2 pulados.
  Achado colateral: 42 entradas V2.1 chegavam comprimidas (`zlib`) porque o
  `ResourceManager` do oracle lia cru; corrigido para inflar via
  `read_entry_payload` (igual às ferramentas nativas) e revalidado em todos os
  comparadores + render de referência. `docs/reverse-engineering/phase-23-dialog.md`.

- Cutscenes (`.cut`, GFF4 `CUT V1.0`): topo = *stage* (tag `0x1389`, `.cub`
  `0x138f`, duração `0x1388`, flag `0x1398`, curvas `0x1393`) com `0x1450`
  atores; cada ator tem tag/template/índice e trilhas (`0x1456`: tipo `0x14b4`,
  início `0x14b5`, fim `0x14b6`, keyframes `0x14b7`, nome `0x1591`). Leitor
  Python `src/dao_port/cutscene.py` e nativo (`native/src/world/cutscene.cpp`,
  `native/tools/dao-cut.cpp`) com digest FNV-1a64 idêntico. Invariante
  início<=fim 9.437/9.437 em 120 arquivos; varredura 200 arquivos 0 erros;
  `compare_cutscene.py` 3.156 checks / 0 divergências (542 V2.2 pulados).
  `docs/reverse-engineering/phase-24-cutscene.md`. Curvas (`CURV`) decodificadas
  (pontos `VERT` + tangentes `TRAN`); interpolação e eventos pendentes.

- Blend trees de cutscene (`.cub`, GFF4 `ANBT V1.0`): lista plana de nós
  (`0xfb5`) com nome `0xfb8`, clipe `.ani` `0xfb9`, peso `0xfba` e quatro links
  `0xfbb`–`0xfbe` (índices de nó, `-1` = nenhum); nome da árvore `0xfb6` = radical
  do arquivo. Leitor Python `src/dao_port/cub.py` e nativo
  (`native/src/world/cub.cpp`, `native/tools/dao-cub.cpp`) com digest FNV-1a64
  idêntico. 150 arquivos: 103.338 nós, clipes sempre `.ani` (ou vazio no nó raiz),
  links sempre em `[-1, nº_nós)`, 0 divergências de nome;
  `compare_cub.py` com 0 divergências de digest.
  `docs/reverse-engineering/phase-25-cub.md`.

- Montagem de cutscene (`.cut`→`.cub`→`.ani`): `src/dao_port/cutscene_assembly.py`
  e `native/src/world/assembly.cpp` resolvem o stage, o blend tree e cada clipe,
  montam um plano (nós com clipe/peso/links, atores, `missing`) e amostram os
  canais num instante `t`. Dois digests FNV-1a64 (plano e amostras@0.5 s)
  idênticos entre Python e nativo. `dao-assemble` (`--cut`/`--scan`) e
  `compare_assembly.py`. Exemplo `100082_morrigan_enters.cut`: 63 nós, 62 clipes,
  0 ausentes, 7 atores, 7.129 amostras@0.5, `plan=0475b5ed5e9441cb`,
  `samples=e9d5929601196718`. `docs/native/phase-26-cutscene-assembly.md`.
- Render de quadro de cutscene: `dao-view --model <m> --cut <cut> [--node i]`
  pega o clipe do `.cub`, compõe sobre o bind e deforma (mesmo caminho do
  `--anim`). Exemplo verificado: `100082_morrigan_enters.cut`, nó 11
  `transition_80_2` → `c_dog.tailwag_exit.ani` (0,667 s) sobre `c_doga_0.mmh` +
  `c_dog_0.msh`; 4 quadros contínuos, sem rasgo/colapso. O modelo é escolhido
  fora do `.cut` porque os atores são placeholders `tools_null`.

- Leitor `.dlg` nativo: `native/include/dao/world/dialog.hpp` +
  `native/src/world/dialog.cpp` espelham `dao_port.dialog` com o mesmo
  `canonical`/digest FNV-1a64 (texto livre fora do digest). A lista de linhas
  (`0x2ee2`) é uma lista genérica (`0xffff`, `list|ref`), lida como struct
  indexada ou lista plana. `dao-dialog` (`--dlg`/`--scan`), `compare_dialog.py`
  e `tests/dialog_tests.cpp`. Varredura completa: **1.754 checks / 0
  divergências**, 81 V2.2 pulados, 0 erros (`alistair_main.dlg`: 3.327 linhas,
  `digest=bd52c223f03c15c4`).

- Tela inicial (rumo ao 1:1): `native/tools/menu_shell.py` não inventa layout —
  usa o **timeline** do `.gfx` (nomes de instância `*_mc`) e injeta os rótulos
  do **talk table** nos mesmos campos de texto que o AS2 preenche com
  `SetText`. Verificado em `mainmenu.gfx` (menu de pausa): seis botões
  Resume Game / Save Game / Load Game / Options / Player Profile / Exit Game.
  Também corrigido o erro de unidades (matriz em twips vs. pontos em pixels).
  Tela título (`startmenu2.gfx`, modo `--mode start`): cenário (nuvens,
  penhasco, espada), logo, lista dourada alinhada à direita nas barras, "Load
  Game" desabilitado (sem save) e brilho de foco em "New Game" — tudo a partir
  do timeline + talk table. Máscaras `ClipDepth`, `BlendMode`, tiling e MATRIX
  de fill implementados; `Cloud2_mc` (matte de nuvem sem blend) é ocultado no
  perfil, conforme screenshot retail.
- Inventário da GUI (Scaleform `.gfx`): a interface são 68 filmes `CFX`
  (`CFX` + zlib + SWF sem cabeçalho, tags padrão + GFx `>=1000`). Índice completo
  da instalação: 225.128 nomes, 55 extensões; **não há `.swf`, `.gui`, `.bik` nem
  áudio indexados**, então a tela inicial não depende de vídeo. `mainmenu.gfx`:
  60 fps, 10 quadros, 276 tags, exporta `__Packages.MainMenu`/`GUISystem`. Leitor
  `native/tools/scan_gfx.py` (varredura: 68 arquivos, 0 erros, 38.459 tags) e
  `tests/test_gfx.py`. `docs/reverse-engineering/phase-27-gui-inventory.md`.

### Completed (fase 39.1 — colocação de objetos)

- **Todos os seis tipos do `ARE` colocados**: `--markers` desenha waypoint (azul),
  som (verde), trigger (vermelho) e stage (amarelo) como octaedros unlit; criaturas
  e placeables já tinham modelo. Contagens do templo batem com o oráculo
  (`waypoint 14, sound 49, trigger 60, stage 4`); corpus: 303 áreas, 8.760
  criaturas, 7.299 placeables, 6.076 waypoints, 5.442 sons, 4.366 triggers,
  1.250 stages.
- Paridade GPU: marcadores idênticos em software e Vulkan (0,02 % de pixels
  diferentes, mesma contagem de pixels de marcador).
- **Som colocado → amostras** (`src/dao_port/sounds.py`): o `SoundList` traz um
  caminho de evento; resolvemos o nome-base contra as famílias de amostras dos
  `.fsb` (variantes numeradas). Corpus: **5.442 objetos de som, 4.713 resolvidos
  (86,6%)**, 310.967 variantes; os 729 restantes dependem da seção de eventos do
  `.fev` (nome do evento ≠ nome da amostra), não de um bug.
- **`.fev` é formato do FMOD, não do jogo**: o DAODecomp mostra o engine entregando o
  arquivo ao `FMOD::EventSystem` (`CContent_FMOD.cpp`), então decodificar a árvore de
  eventos = reimplementar o compilador do FMOD Ex. Três caminhos foram medidos e
  abandonados com números (layout do FEV1, variante com GUID de 16 bytes, somar as
  37.337 ondas declaradas nos `.fev` ao índice): nenhum passa de 4.713/729.
  Ver `docs/native/phase-40-audio-fsb.md`.
- **Correção de rótulo**: a tabela final do `.fev` liga amostra → **banco**, não
  amostra → evento (confirmado num `.fev` de dois bancos).
- **GPU: alpha cutout + tint no shader.** `flags.w` (cutout), `info.xyz` (tint) e
  `info.w` (luminância de cabelo) usados no `dao_simple.frag`; paridade no templo
  `0,02 %` (1 ator) e `0,09 %` (5 atores, 72.812 triângulos) com
  `DAO_VK_NEAREST=1`.
- **GPU: `tint_mask` também no shader** (segundo sampler no set 1; modo em
  `info.w`: 0 tint, 1 luminância, 2 máscara). Mesmo enquadramento: 5 atores
  **0,09 % → 0,03 %**. Sem caminho de sombreamento só-software restante no viewer;
  o resíduo é arredondamento de amostragem.

### Completed (fase 39.2 — física: semântica das formas)

- `phy_scene.py` passou a ler os campos que o schema do engine nomeia e que
  estavam sendo descartados: material físico (6059), **grupo de colisão** (6245),
  **máscara de colisão** montada dos 10 bytes (6063, 6065–6070, 6277, 6295, 6305)
  com as duas derivações do engine (bit alto quando há qualquer bit; 0x2000 quando
  não é fadeable e tem 0x20), `allowEmitterSpawn` (6244), `fadeable` (6252) e o
  volume do objeto (6237).
- Correção de rótulo: 6241 é o **nome da forma** (`CollisionBox03`) e 6059 é o
  **material**; o leitor usava 6059 como nome primário.
- Amostra (`c_berkbeara_0.phy`, 17 formas): todas caixa, grupo 0, máscara
  `0x81000002`, `allowEmitterSpawn` verdadeiro, `fadeable` falso, material vazio.
- Teste unitário cobre a montagem da máscara.
- **Espelhado no C++** (`native/src/physics/phy_scene.cpp`, `PhyShape::material`,
  `group`, `collision_mask`, `allow_emitter_spawn`, `fadeable`, `PhyScene::volume`),
  incluindo a troca de rótulo do nome (6241 antes de 6059).
- Paridade: `dao-phy-scan` × `compare_phy_scan.py` com uma coluna nova de digest
  semântico (`attrs_digest`). **19.451 rótulos nos dois lados, `diff 0`** — o
  corpus inteiro, incluindo os 6.688 `.phy` dentro dos containers de `Addins/`.
- **Filtro de colisão estática (opt-in)**: máscara medida — nível `0x20`/`0x10000`,
  personagem `0x2`, grupo sempre 0. `is_static_world()` separa 84 formas estáticas
  de 1 não estática em 170 `.phy` de duas áreas. O significado de cada bit continua
  não decodificado, então a regra é correlação, não formato.
- **Consulta de piso por colisão** (`height_at` em `collision_scene.py`): raio para
  baixo contra o soup de triângulos em espaço de mundo, com `--floor X Y` em
  `dao_port.area_collision`. Medido em `lak401d` (19.466 triângulos):
  `(-11.52, 16.40)` → altura **1,256**, suportado; `(3.0, 79.70)` → **sem apoio**.
  É o primeiro teste que responde "existe chão aqui?" a partir da geometria, e não
  de uma célula de nav grid.
- **Convenção do soup de colisão conferida por extensão**: `x −74,6..116,0`,
  `y −30,9..248,0`, `z −10,3..41,2` em `lak401d` — os dois eixos longos são
  horizontais e `z` é a altura, ou seja `height_at` está no eixo certo. A câmera do
  usuário estava em `y = 4,95` (espaço de render) sobre um piso de colisão em
  `z = 1,256`: **3,7 m de folga, coerente** — não há divergência entre visual e
  colisão, ao contrário do que a primeira leitura sugeriu.
- **Sondagem esparsa é do dado, não do leitor**: dos 9 pontos amostrados em volta de
  `(-11.52, 16.40)`, só 3 têm superfície (1,256 / 24,69 / 24,33) e o soup tem 19.466
  triângulos cobrindo 190 × 279 m — a ruína é oca em vários trechos.
- **Os `.phy` da casca do nível são vazios**: os 31 `lak401d_*.phy` do índice
  (`_ll`/`_lc`) parseiam como GFF4 PHY válido com **0 formas** (2 KB cada). A
  colisão do nível vem dos **modelos posicionados** (tiles, props), não da casca —
  é o que explica os 19.466 triângulos sem nenhuma das 31 cascas contribuir.
- **Caminhar sobre colisão** (`dao-area-view`): `CollisionSoup` world-space do
  `.opf` estático mais os `.phy` dos modelos posicionados + `WalkGate` (piso no destino e degrau ≤ 0,45 m;
  pé segue a altura, sem soup cai no nav grid). Composição idêntica à do oráculo
  (pose da sala × modelo × forma), sem `tile_shrink`/`stacked_offset`.
  Paridade `--no-static`: **9.877 triângulos nos dois lados** e as mesmas alturas.
  Headless `--walk-test`: leque de 16 rumos, colisão × nav grid lado a lado.
  Do spawn do templo, com **só colisão** o jogador fica numa ilha de **6 m**
  (14 rumos param num buraco, não numa parede) enquanto o nav grid abre 20 m.
  **Correção de rumo**: o nav grid é a fonte de caminhabilidade (modelo do motor
  de 2009); a colisão entra como altura e como veto de degrau > 0,45 m, e buraco
  significa altura desconhecida, não parede. Com o portão invertido, colisão e nav
  coincidem em 13 dos 16 rumos, a colisão veta 1 (90°: 13,80 × 20,00 m, degrau
  real) e 270° fica aberto por 20 m.
- **`.opf` estático no nativo**: 9.589 triângulos somados aos 9.877 dos modelos dão
  **19.466, o mesmo número do oráculo**. O `.opf` **não está no índice de recursos**
  (envia solto: `packages/core/env/lak401d.opf`, 8,3 MB, como os áudios), então o
  viewer cai para o caminho solto quando o índice não tem.
  Paridade de alturas em 9 pontos da grade: `(-11.52, 12.40)` → nativo **24,690** ×
  oráculo **24,68977297655432**; `(-7.52, 12.40)` → **24,334** × **24,33407840893511**;
  `(-11.52, 16.40)` → **1,256** × **1,2559571577512898**; os outros seis "sem apoio"
  nos dois.
- **A* nos dois lados** (`nav_path.py`, `src/world/nav_path.cpp`): 8 vizinhos,
  custos inteiros (1000/1414), ordem fixa, sem cortar quina; mesmos digests fixados
  nas duas suítes (`3ec7b5cbec5a687e`, `ef02bba37673068b`, `fb6f1fc6bd05f058`).
  Oráculo em grids sintéticos porque o leitor de ARL do Python pula as listas
  `NAVI` em massa de propósito.
- **Andar caminho real** (`--path`): 183 células → **91,97 m, 0 recusas**; 103
  células → **50,93 m, 0 recusas**; piso −4,04..−3,97. Achou três defeitos que a
  paridade não pegaria: teto lido como piso (19,133 m acima do piso em
  `(0.42, 2.72)`), altura seguindo para o telhado, e revalidar o nav a cada 10 cm
  recusando caminho legal (canto diagonal).
- **Caminho × gatilhos do cenário**: andar um caminho agora testa os **60 triggers**
  do templo contra a rota andada (raio 1,5 m, que é a largura de um vão de porta).
  Rota do spawn ao fundo do templo (91,97 m) cruza **2 de 60**:
  `urn200tr_genitivi_intro` em `(0.26, -4.40, -1.52)`, passo 70, 0,16 m da rota; e um
  trigger **sem tag** em `(0.09, 26.49, 0.50)`, passo 403, 0,33 m. Ou seja: o caminho
  entra na cena de abertura — é o primeiro dado de transição de área ligado ao
  movimento.
- **Cadeia do gatilho resolvida**: a linha do `TriggerList` no `.are` não tem campo
  de script; ele vem do template `.utt` (`EventScript`). No templo:
  `urn200tr_genitivi_intro` → `gen00tr_talk.ncs`, 9.106 bytes, digest
  `d22f2cb56276cb32` em `packages/core/data/designerscripts.rim`; o digest bate com
  o FNV do oráculo sobre os mesmos bytes. O outro gatilho cruzado é **região de
  som** (`Type = 4`, `ReverbPreset "DA custom large chamber"`, `SoundList`), sem
  `TemplateResRef` — nem todo gatilho é transição.
- **NWScript (`.ncs`) decodificado**: `src/dao_port/ncs.py` lê cabeçalho
  (`NCS V1.0`, `0x42`, u32 com o tamanho **do arquivo inteiro**), opcode + byte de
  tipo por instrução, e **`action` tem sempre 5 bytes** (tipo, u16 rotina, u8
  contagem de argumentos) — os argumentos **não** vêm embutidos, foram empilhados
  pelas instruções anteriores; foi o layout do xoreos (com argumentos inline) que
  desalinhava a leitura em offset 165. Com isso, **253/253 scripts de
  `designerscripts.rim` andam até o comprimento declarado**, incluindo
  `gen00tr_talk.ncs`: **1.363 instruções**, 56 rotinas distintas, e as strings do
  gatilho — `TRIG_TALK_SPEAKER`, `TRIG_TALK_REPEAT`, `TRIG_TALK_DIALOG_OVERRIDE`,
  `TRIG_TALK_SET_PLOT`, `TRIG_TALK_SET_FLAG`, `TRIG_TALK_SET_PLOT2`.
  10 testes no oráculo (2 deles varrem o corpus retail).
- **Varredura do corpus inteiro**: 2.884 `.ncs` no índice, **2.744 andam** até o
  comprimento declarado, **140 falham** — todos com `bad NCS signature` em payloads
  de `Addins/` (`08 5a 34 27…`): são os DLC V2.2 protegidos, que a política do
  projeto manda deixar opacos. Opcode `0x2E` (ausente da tabela do xoreos) foi
  medido como **2 bytes** (opcode + tipo), o único tamanho que faz a varredura cair
  exatamente no fim declarado.
- **Ids de ação resolvidos pelo dado do jogo**: `script.ldf` (306 KB em
  `patch003.erf`, BioWare 2007) declara **653 ações** no formato
  `int GetLocalInt( object, string ) = 63;`. O script do gatilho do templo fica
  legível: 56 rotinas, **55 declaradas** (só `504` não), com
  `GetLocalInt` ×11, `GetLocalString` ×7, `IsFollower`/`GetHero`/`ToString` ×5,
  `SendGameEventRunDatabase` ×4 — gatilho de conversa guiado por variáveis locais.
  4 testes (`tests/test_script_ldf.py`), um varrendo o `script.ldf` retail.
- **Os patches não são superset, e a tabela tem lacuna**: quatro cópias de
  `script.ldf` — base 651, patch001 653, **patch002 657**, patch003 653. O patch003
  **não** contém tudo do patch002: faltam 443 `GetConversationEntryParameter`, 860
  `RequestTarget`, 861 `SetPlotActionCooldown`, 862 `IsPackageLoaded`. Escolher "o
  patch mais novo" perde declarações; agora a resolução é a **união** (657).
  Ainda assim sobram **20 ids chamados e não declarados** (691 chamadas), com
  `712` sozinho em **268** chamadas — `cscript.ldf` é outro espaço de ids (160
  ações, 0..171) e não cobre. 7 testes, incluindo a união e a lacuna medida.
- **Gatilho "dispara" em análise**: `trigger_state.py` junta a linha do ARE, o
  template `.utt` e o script, e responde o que o objeto leria ao ser cruzado. As
  variáveis **não estão no ARE** (a `VarTable` da linha está vazia) e sim no
  template, 17 entradas. Para `urn200tr_genitivi_intro`:
  `TRIG_TALK_SPEAKER = urn110cr_genitivi`, `TRIG_TALK_REPEAT = 0`,
  `TRIG_TALK_ACTIVE_FOR_PLOT = 8CE4023E92AE438DABFA2CDAB9A8290E`,
  `TRIG_TALK_ACTIVE_FOR_FLAG = 12`, `TRIG_TALK_NO_TALK_IF_STEALTH = 0`.
  O script faz **18 leituras** de variáveis locais (4 delas de nomes que o objeto
  não declara, logo respondem 0) e **1 escrita** (`CREATURE_RULES_FLAG0`). O leitor
  nativo imprime a mesma tabela ao cruzar o gatilho (`--path`).
  Recuperação de argumento é **heurística de proximidade**, não uma VM: diz o que é
  lido e com que valor, não decide ramificações.
- **VM de pilha (parcial, honesta)**: `script_vm.py` executa o subconjunto provado —
  pilha tipada, aritmética/comparação/lógica/shifts, saltos, chamadas, retornos e as
  movimentações de frame (`cptopsp`/`cpdownsp`/`movsp`/`bp`) — e **duas** funções de
  motor (`GetLocalInt`/`GetLocalString`, cujo comportamento as tabelas de variáveis
  demonstram). Qualquer outra função levanta `UnimplementedRoutine` com o id: melhor
  parar do que inventar semântica.
  Medido: `gen00tr_talk.ncs` executa **140 instruções** e **toma a primeira decisão
  de jogo**: `GetEventType(ev) == EVENT_TYPE_ENTER` → `8 == 8`, verdadeiro (o número
  vem de `script.ldf`, `EVENT_TYPE_ENTER = 8`). Para em **`IsModalAbilityActive`
  (id 726)**, que exige estado vivo da criatura.
  **Modelo de pilha corrigido**: a pilha é pré-alocada com SP móvel — `cpdownsp`
  escreve sem liberar e `movsp` é quem libera. Tratá-la como lista que apaga na
  cópia perdia o evento (ele virava um zero reservado), e o sintoma foi o guarda
  nunca enxergar o evento. 8 testes sintéticos + o retail.
- **Cadeia do falante**: `TRIG_TALK_SPEAKER` → `.utc` (`DialogResRef`, `Plot`,
  `TeamId`, `IsPlotGiver`) → `.dlg`. Medido em `urn110cr_genitivi`:
  `DialogResRef = urn110_genitivi`, `Plot = 1`, diálogo com **624 nós** e 9 raízes.
  Novo `dao_port/speaker.py` + CLI (`python -m dao_port.speaker <root> <tag>`), 3 testes.
- **Tabelas de fala são GFF4 `TLK `, não TLK V3**: o leitor V3 lia lixo
  (`core_en-us.tlk`: ids 274524, 18.060 × `0xFFFFFFFF`). O leitor GFF4 correto dá
  **69.126 entradas** (campo 19001 = lista de `STRN`, id 19002, texto 19003).
  `read_talk_table_any` escolhe pelo magic.
- **O texto do diálogo vem da tabela do MÓDULO**, não da `core`: os strref indexam
  `modules/single player/data/talktables/singleplayer_en-us.tlk` (**146.066 ids**,
  declara 194.753 entradas — acima do limite genérico de 100k do leitor GFF4, que é
  levantado só para tabelas de fala). A `core` (51.846 ids) tem codex/UI.
  Resultado medido no Genitivi: raiz 0 (strref 62240) = *"My own expedition! My own
  team... I can't wait to get going!"*, raiz 9 = *"If it isn't the champion who
  succeeded in the quest for the Sacred Urn!"*, raiz 21 = *"I didn't expect to see
  you so soon, my friend. Do you bring good news?"*. `OWNER`/`PLAYER` no nó são
  papéis, não tags: `OWNER` resolve para a tag da criatura.
- **Percurso do grafo de diálogo**: `walk_conversation` segue os links de cada nó
  (campo 12400) a partir de uma raiz, com conjunto de visitados (termina em laço) e
  mapeamento de papel → falante. Medido no Genitivi a partir do nó 0 (4 réplicas):
  nó 0 → *"My own expedition! My own team..."*, réplica 267 *"Why are you still here
  then?"* → nó 1 *"Oh, so much preparation!..."* → … 12 linhas reais. **Fato do
  dado**: réplicas como 168847/168848 existem na tabela com texto **vazio** — são os
  nós "continuar" do editor, não falta de leitura. Condições/scripts dos nós ainda
  não são avaliados (precisa da VM no laço).
- **O script do gatilho roda até o fim**: com `GameState` (herói, seguidores,
  habilidades modais, módulo) respondendo `IsFollower` (129), `GetHero` (502),
  `GetModule` (224) e `IsModalAbilityActive` (726), `gen00tr_talk.ncs` **completa**
  — `halted retn`, **168 instruções**, 1 decisão (`8 == 8`, verdadeiro), **0
  escritas**, com ou sem herói no estado. Antes parava na instrução 140.
  Semântica declarada: um runtime novo **não tem** partido nem habilidade modal ativa,
  e diz isso; não inventa "stealth ligado".
- **NCS no C++ com paridade byte a byte**: `native/{include,src}/content/ncs.{hpp,cpp}`
  (cabeçalho, tabela de 51 opcodes com larguras, `read_ncs_bytes`, `script_digest`) +
  `native/tools/dao-ncs-scan.cpp` + `native/tools/compare_ncs_scan.py`. Varredura:
  **253 scripts / comparados 253 / falhas 0 / divergências 0** em
  `packages/core/data/designerscripts.rim`; `gen00tr_talk.ncs` =
  `length 9106, 1363 instruções, 88 strings, digest bbbcd842c51c2b03` nos dois lados.
  Teste nativo `dao-ncs-tests` fixa o mesmo digest sintético do oráculo
  (`0c8af765a972e9c1`). ctest agora 31.
- **`script.ldf` no C++**: `native/{include,src}/content/script_ldf.{hpp,cpp}` +
  `native/tools/dao-script-ldf.cpp` + `native/tools/compare_script_ldf.py` +
  `dao-script-ldf-tests`. Paridade: `script.ldf` **653 ações, digest
  7f69b6c4edc6b8e4**; `cscript.ldf` **160 ações, digest b1c7b52809757e9a** — iguais
  nos dois lados. **Fato medido**: 11 declarações do arquivo da BioWare têm espaço
  entre o nome e o `(`, e um scanner que exigia `nome(` perdia exatamente essas 11
  (642 em vez de 653) — o mesmo tipo de perda silenciosa que já mordeu na pilha.
- **VM no C++**: `native/{include,src}/content/script_vm.{hpp,cpp}` (pilha SP/BP,
  `cpdownsp` sem liberar, `movsp` liberando, aritmética/comparação/lógica/bitwise,
  `jsr`/`retn`, `GameState`) + `native/tools/dao-script-run.cpp` +
  `native/tools/compare_script_run.py`. Varredura comportamental em
  `designerscripts.rim`: **253 scripts, 252 idênticos** (instruções, motivo da parada,
  decisões e escritas). `gen00tr_talk.ncs`: **168 instruções, `retn`, decisão
  `8 == 8` tomada, 0 escritas** — igual ao oráculo.
  **253/253 idênticos** após corrigir uma ordem de argumentos errada nos DOIS lados:
  `arguments` está em **ordem de parâmetro** (o primeiro parâmetro é o primeiro
  desempilhado), então em `GetLocalInt(oObject, sVarName)` o nome é o **último**
  argumento, e em `SetLocalInt(oObject, sVarName, nValue)` o nome fica **antes do
  valor**. Medido em `gen00tr_talk` (320 e 8605) e `ai_enable` (53). Antes disso os
  dois lados liam `arguments[0]` como nome — o valor do objeto — e acertavam por
  acidente porque o default era 0.
- **Teste hermético da VM nativa**: `native/tests/script_vm_tests.cpp`
  (`dao-script-vm-tests`, ctest `script-vm`) — 6 checagens com scripts montados à mão
  (bytes fixos): leitura de local pelo **último** argumento, escrita+leitura de local
  (registra `SetLocalInt`/`XY` e devolve 7), `add` de duas strings → `"ab"`,
  `cpdownsp` fora da pilha viva → erro, guarda de evento (`GetEventType == 8`, decisão
  registrada, resultado 1) e consultas sobre `GameState`. Não depende da instalação.
- **Aritmética com operando não numérico falha nos dois lados**: um script do jogo
  (`neg` sobre string) derrubava o oráculo com `TypeError`; agora ambos param no
  mesmo offset com `ScriptVmError`, em vez de inventar zero.
- **Gatilho instanciado no runtime**: `native/{include,src}/world/trigger_state.{hpp,cpp}`
  junta a linha do ARE (que coloca o gatilho e pode sobrescrever variáveis) ao template
  `.utt` (defaults + `EventScript`) e ao script; `AreaObject` agora carrega o
  `VarTable` do próprio objeto. Ferramenta `dao-trigger-run <root> <area> <tag>`:
  medido em `urn200ar_ruined_temple` / `urn200tr_genitivi_intro` →
  **template `urn200tr_genitivi_intro`, script `gen00tr_talk`, 17 variáveis,
  168 instruções, `retn`, decisão `8 == 8` tomada, 0 escritas** — exatamente os
  números do oráculo, agora sem Python no caminho.
- **Diálogo no runtime**: `native/{include,src}/content/dialog.{hpp,cpp}` (GFF4 `.dlg`:
  raízes 0x2EE0, nós 0x2EE2, fala 0x2FA9 como **referência de talk** — `ValueKind::tlk`,
  só o `strref`; falante 0x2FAA com papel `OWNER`/`PLAYER`; links 0x3070) e
  `walk_dialog` em profundidade com conjunto de visitados. Ferramenta
  `dao-dialog-walk <root> <resref> [--start --owner --steps]` resolve o texto pelas
  tabelas de fala (core primeiro, módulo depois). Medido em `urn110_genitivi` a partir
  do nó 0: **624 nós, 9 raízes, 4 respostas** no nó 0 e as mesmas linhas do oráculo
  (*"My own expedition! My own team..."* → *"Why are you still here then?"* → *"Oh, so
  much preparation!..."*) — com os nós de continuação vazios, como no dado.
- **Condições de diálogo: não existem no `.dlg`** — varredura dos **1.835 `.dlg`**:
  zero marcadores `SCRP`/`cond`; os nós carregam rótulo (12100), falante/ouvinte
  (12202/12203, às vezes **tags** reais como `aoa100cr_survivor_1`), fala (12201),
  links (12400), VO e retrato (12218, 40 nós). O passeio atual é tão completo quanto o
  dado permite; o que decide quais respostas aparecem vive na lógica de plot/eventos
  do módulo, fora do `.dlg`.
- **Rotinas de motor que faltavam, medidas**: `SubString` (102), `FindSubString` (103),
  `GetEventObject` (117), `SendGameEventRunDatabase` (175, registrado em
  `result.dispatched`) e `GetObjectByTag` (211) nos dois VMs, mais `nop2`/`op2e`
  (0x2D/0x2E) como no-ops (a largura já estava fixada pela varredura de 253 scripts).
  **Correção de semântica**: `IsObjectValid(OBJECT_INVALID)` era **1** no oráculo (o
  fallback criava um `ObjectState` para tag vazia) e **0** no C++ — divergência que
  levou `showstats.ncs` a ramos diferentes. Agora é 0 nos dois: referência sem tag não
  é válida.
  Medido com contexto de evento (`trigger_enter`, tipo 8): **57 de 253** scripts
  completam (`retn`), contra 5 sem evento. Cauda restante: 104 (28), 399 (28), 96 (16)
  — rotinas de IA/efeitos/música que exigem estado que o runtime ainda não tem.
- **Rotinas de texto e de evento (lote 2)**: `GetStringLength` (96), `StringToInt` (51),
  `IsStringEmpty` (104), `GetEventInteger` (113), `GetEventString` (119) e
  `SetMusicIntensity` (486, registrado como `music_intensity` em `dispatched`).
  **Fato medido**: `GetStringLength` conta **bytes UTF-8**, não caracteres — contar
  caracteres fazia o oráculo divergir do runtime em toda linha acentuada.
  **Formatação**: a mensagem de opcode desconhecido no C++ imprimia o valor decimal sob
  o prefixo `0x` (`0x32` saía como `0x50`), o que parecia instrução diferente.
  Com contexto de evento: **63 de 253** scripts completam.
  **Divergência aberta (1 de 253)**: `astest.ncs`. Rastreado até a instrução: em 500 um
  `const` de string **vazia** é empilhado, e em 504 o `neq` compara contra o slot
  abaixo, cujo valor é `"1"` no oráculo e `""` no runtime; o `jz` de 506 então salta em
  um lado e não no outro. A tabela de variáveis do próprio oráculo termina com
  `RUNSCRIPT_VAR = ''`, ou seja, **aquele `"1"` não tem origem no dado do script** — o
  lado errado pode ser o oráculo. Não mexi em nenhum dos dois para "fazer bater" sem
  entender; segue aberto com esta evidência.
- **Consultas de objeto** (`ObjectState`): `GetTag` (209), `GetObjectType` (207,
  tipos de `script.ldf`: trigger 128, creature 32, placeable 512, area 8),
  `IsObjectValid` (206) e `GetObjectActive` (141) respondem a partir do estado do
  objeto. **Não avançou a fronteira**: o script do Genitivi para na mesma instrução
  140 em `IsModalAbilityActive` (726), que precisa de estado de criatura (habilidades
  modais) — que o runtime ainda não modela. 10 testes sintéticos + o retail.
- **Harness de `.phy` corrigido**: `compare_phy_scan.py` usava um leitor local que só
  inflava payload quando havia tamanho descomprimido declarado (V2.2), então entradas
  comprimidas de V2.0/V2.1 saíam do scan. Agora usa `read_entry_payload`.
- **O motivo real dos 10 mil ausentes era um `except Exception`**: o digest novo
  estourava `AttributeError` em toda forma com grupo e o harness engolia por
  entrada, então 6.688 `.phy` de `Addins/` evaporavam sem uma linha de log. O
  `except` agora é estreito (`OSError`, `ValueError`) e conta o que pulou — lacuna
  silenciosa em harness é pior que harness lento.

### Completed (fase 40 — áudio)

- **Arquivos soltos**: `src/dao_port/loose_files.py` + `ResourceManager.loose`
  (`read_loose`/`find_loose`/`list_loose_extension`). Motivo: 2.449 `.fsb`,
  2.417 `.fev` e 57 `.bik` estão no disco e **zero** no índice de containers.
- **FSB4**: `src/dao_port/fsb.py` (oráculo) e `native/src/audio/fsb.cpp` +
  `native/tools/dao-fsb-scan.cpp`; paridade byte a byte em varredura completa:
  `banks 2449 samples 103439 failed 0`, codecs `mp3 86600` / `ima_adpcm 16839`,
  digest `ec84b140fbdc2fd7`, `diff` das saídas = 0 linhas.
- Armadilhas registradas: `recordSize` conta o registro inteiro (avançar
  `2+recordSize` desalinha); `channels` está em `+60`, não `+58`.
- **FEV1 (parte verificada)**: `src/dao_port/fev.py` + `native/src/audio/fev.cpp`
  + `native/tools/dao-fev-scan.cpp`; paridade completa: `files 2417 categories
  13859 failed 0`, digest `97985aba486a4dab`, `diff` = 0 linhas; 2.450 wave banks
  resolvem para `.fsb` existente e 11 não (nomes de barramento como
  `master_reverb`/`audio_categories`, que não são bancos de amostra).
  **Mapeamento evento → amostra derivado** (`extract_sound_table`): tabela final
  com `(wave, evento, índice da amostra, duração_ms, volume)`, localizada por
  conteúdo e **validada contra o `.fsb`** (nome tem de casar e índice tem de
  apontar para a mesma amostra). Cobertura: **2.314 de 2.417 arquivos (95,7%)**,
  **45.054 entradas**; 12 sem banco de amostras, 69 não verificados (variantes de
  idioma de VO). Paridade C++×Python: `diff` = 0 linhas. Foi a paridade que achou o
  defeito: o oráculo aceitava parse parcial de tabela (2.336 tabelas, contagens
  divergentes); exigir o `count` completo alinhou os dois lados. Os objetos de evento em si (parâmetros, camadas) continuam sem
  decodificação: o layout herdado do FEV1 passa 2–6 bytes do fim de todo arquivo.
- **IMA ADPCM decodificado**: `src/dao_port/adpcm.py` + `native/src/audio/adpcm.cpp`
  + `native/tools/dao-adpcm-scan.cpp`, testes `tests/test_adpcm.py` e
  `native/tests/adpcm_tests.cpp`. Varredura completa: **16.839 samples, 0
  divergências** entre frames decodificados e `length` declarado; paridade
  Python×C++ em 150 samples com `diff` = 0 linhas. `length` conta **frames**
  (não amostras intercaladas) — foi o erro que a verificação pegou, junto com o
  preditor não gravado no oráculo e a divisão indevida por canais.
  Export para escuta: `dao_port.adpcm --export <bank> <sample> <out.wav>`
  (conferido com `ffprobe`/`volumedetect`).
- Doc: `docs/native/phase-40-audio-fsb.md`; origem dos layouts registrada em
  `THIRD_PARTY.md` (xoreos `6774724`, GPLv3).

### Completed (fase 41 — primeiro shell jogável)

- Correção de registro: o menu **não** estava quebrado. O quadro em branco veio de
  eu ter chamado `native/tools/render_gfx.py` (quadro 0, só formas, sem rótulos)
  em vez de `menu_shell.py` (quadro 40 do perfil, rótulos via talk table, clipes
  escondidos, layout). `--mode start` = `startmenu2.gfx`, `--mode pause` =
  `mainmenu.gfx`.
- `native/tools/bake_menu.py`: grava `<prefixo>.png/.rgba/.rows/.json` a partir do
  quadro que o `menu_shell.py` desenha. As linhas de botão vêm do filme (matrizes
  compostas dos clipes nomeados), não dos pixels — a detecção por cor foi tentada
  antes e falhou (logo e cenário tão claros quanto o texto; `LoadGameButton`
  esmaecido). Medido: x=604; y=388/422/490/558/592/626 para New Game, Load Game,
  Downloadable Content, Options, Credits, Quit.
- `native/tools/dao-game.cpp` (novo binário `dao-game`, opcional como os demais
  que usam SDL): janela, quadro do menu como textura, foco por teclado (↑/↓ ou
  W/S), Enter ativa, Esc sai; a marca de foco é composta na CPU para que `--shot`
  registre exatamente o que a janela mostra. **New Game** inicia
  `dao-area-view --area bhn100ar_castle_cousland --interactive` (origem Nobre
  Humano; `--area` troca), `Quit` fecha, `Load Game` avisa que não há save;
  `--dry-run`/`--activate` tornam o caminho menu → área verificável por stdout.

### Completed (fase 41.1 — escolha de origem e teclado no Wayland)

- `dao-game`: `New Game` passou a abrir a escolha das seis origens, cada uma com a
  área onde a história começa, todas abertas antes com `dao-area-view` para não
  oferecer um caminho que já falha: Human Noble `bhn100ar_castle_cousland`,
  Dalish Elf `bed200ar_dalish_camp`, City Elf `den300ar_elven_alienage`, Mage
  `bhm500ar_tower_harrowing`, Dwarf Noble `bdn120ar_royal_palace`, Dwarf Commoner
  `bdc200ar_slums`. `1`-`6`/setas escolhem, `Enter` abre, `Esc` volta; o nome vai
  para o título da janela e seis quadrados marcam a escolha, porque o runtime ainda
  não desenha texto. `--area` pula a escolha; `--pick N` injeta as teclas para
  testar sem janela.
- Corrigido um defeito real de teclado: o fallback era
  `static_cast<SDL_Keycode>(scancode)`, que compara números de scancode com valores
  `SDLK_*` (scancode 26 não é `SDLK_w`). No Wayland o `keysym` chega 0 para letras
  (setas e modificadores chegam), então WASD não andava. Agora o fallback usa
  `SDL_GetKeyFromScancode` — que consulta o mapa de teclado do compositor — nos dois
  binários. Verificado por build + `ctest` 33; a confirmação em Wayland real ficou
  com o usuário, que roda na sessão gráfica.
- Verificado por imagem: `--activate --frames 3 --shot` mostra os seis quadrados
  com o primeiro aceso; `--activate --pick 2 --dry-run` imprime
  `dao-area-view … --area bed200ar_dalish_camp --interactive`. Feito.

### Completed (fase 41.14 — o VM já modela a troca de área)

- Transição de área **não** é campo de dado: não existe `LinkedTo`/`Transition` em
  waypoints, placeables nem nos `.utt` do castelo. É ação de script:
  `int DoAreaTransition(string sArea, string sWaypointTag)` (ação **745** em
  `script.ldf`). As assinaturas vieram do próprio `script.ldf`, não de suposição.
- O VM (C++ e oráculo Python, em lockstep) ganhou três rotinas: `GetParty` (83,
  devolve a criatura — o runtime tem um ator só), `HandleEvent` (121, **reconhecida e
  não repassada**: não há registro de script por objeto) e `DoAreaTransition` (745,
  que **registra o pedido** em `ExecutionResult::transitions` e devolve 1; quem carrega
  a área é o host). `dao-trigger-run` passou a imprimir `transitions`.
- Efeito medido: `bhn100tr_start` agora corre até `retn` (parava em `HandleEvent`);
  `bhn100tr_night_transition` avança até `GetPlotEntryName` (665). Nenhum dos dois
  pediu transição com o evento 8 — o caminho real desses gatilhos passa por tabela de
  plot, e essa é a próxima peça de serviço do VM.

### Completed (fase 41.13 — escolher respostas no diálogo)

- A conversa deixou de ser uma lista linear. `dao::content::DialogSession`
  (`native/src/content/dialog_session.cpp`) mantém um nó por vez, segue sozinho os nós
  **sem texto** (cues de direção/animação) e, quando o nó tem mais de um link, oferece
  as respostas numeradas. `walk_dialog` continua existindo para inspeção linear.
- No visualizador: `1`–`9` escolhem a resposta, `Espaço` avança (e recusa quando há
  escolha pendente), `Esc` fecha. A caixa mostra a fala, as opções e o rodapé
  `PRESS 1-N TO REPLY`; as opções também saem no terminal.
- Conferido em `bhn100ar_castle_cousland` (`bhn100cr_guard2`, 11 nós): o guarda
  oferece três respostas — "Those Howe bastards! How dare they!", "Good evening, my
  lord.", "Good evening, my lady." — e escolher a primeira continua a conversa.
  `--talk-advance N` escolhe a primeira resposta automaticamente quando há ramo, para
  que o caminho continue verificável sem teclado.
- Regressão coberta por `native/tests/dialog_session_tests.cpp` (ctest
  `dialog-session`), montado com um `DialogFile` sintético: pula nó silencioso, exige
  escolha quando há ramo, aplica a resposta escolhida, prefere a talk table ao texto
  embutido e trata conversa vazia.

### Completed (fase 41.12 — texto de verdade e menu sem zoom)

- A fonte 5x7 escalada em 2x a 1080p vira blocos, não letras. Com FreeType (opcional,
  `find_package` no CMake) o runtime rasteriza um TTF do sistema num atlas no tamanho
  que o quadro precisa (`--font <ttf>`, `--no-font` para forçar a 5x7): 19 px a 1080p,
  11–13 px em telas menores. Sem FreeType ou sem fonte, cai na 5x7 sem quebrar o build.
- O menu "dava zoom e o texto sumia": `dao-game` escalava a textura levando em conta
  `SDL_GetRendererOutputSize` **e** `SDL_RenderSetLogicalSize`, aplicando o fator duas
  vezes — a 1920x1080 o destino saía 1440x1080 em espaço lógico, isto é, 2700x2025
  pixels de janela. Agora o blit é o retângulo lógico inteiro.
- Verificado: quadro 1920x1080 com `AREA …`/`MODE …` no topo e caixa de diálogo
  legíveis em fonte suave (`bhn100cr_guard2`: "Good evening, my lord.").

### Completed (fase 41.11 — janela em 1080p e raiz checada)

- `dao-game` abria a janela em 1024×768 (o tamanho do próprio filme do menu) e não
  repassava tamanho nenhum ao `dao-area-view`, que caía no seu padrão. Agora abre em
  1920×1080, aceita `--width/--height/--fullscreen` e repassa o mesmo tamanho para a
  área. O menu continua no espaço de coordenadas do filme (`RenderSetLogicalSize`),
  porque as posições das linhas vêm das matrizes compostas do `.gfx`.
- Raiz vazia (variável de shell não definida vira argumento vazio) abria o menu e só
  falhava ao entrar na área. O `dao-game` agora recusa de imediato, com a dica do
  fish (`set -x ROOT ...`).
- O fallback para software não roda mais quando o visualizador sai com código 2
  (argumento inválido): a mensagem "GPU window failed" escondia a causa real.

### Completed (fase 41.10 — conversas dentro da área)

- `dao-area-view` agora conversa: `T` procura a criatura mais próxima que tenha
  diálogo e abre a caixa; `Espaço` avança, `Esc` fecha. Cada linha vai também para o
  terminal (`dao: <falante>: <texto>`), que é como isso é verificado sem teclado:
  `--talk` abre a conversa no quadro parado e `--talk-advance N` anda N linhas.
- Campo certo: criaturas usam **`DialogResRef`** no `.utc`; **`Conversation`** é campo
  de *placeable* (`.utp`). Ler só `conversation` resultava em "no conversation" para
  todas as 57 criaturas do castelo — o dado estava lá, no campo vizinho.
- Nós sem texto (cues de direção/animação, ou strref não resolvido) são pulados e
  contados no terminal, em vez de virarem uma caixa vazia.
- Conferido em `bhn100ar_castle_cousland`: `bhn100cr_servant_m` → 6 nós, 3 com texto
  ("We must get out! They're slaughtering everyone!", "Maker help us all! We're
  going to die!"), caixa desenhada com painel translúcido, `2/3 SPACE NEXT ESC CLOSE`.
- HUD e caixa passaram a escalar com a altura do quadro (1x a cada 480 linhas): a
  1080p o texto sai 2x. Antes era 1x em qualquer resolução e ilegível a 1080p.
- Defeito encontrado: a caixa e o HUD compartilhavam as malhas; a caixa limpa os
  buffers e os backends rasterizam depois de gravar o quadro inteiro, então o HUD do
  topo desaparecia. Agora são malhas separadas.

### Completed (fase 41.9 — HUD desenhado pela GPU)

- O HUD do visualizador existia só no caminho por software: o texto era misturado
  nos pixels devolvidos por `resolve()`, e no `--present` não voltam pixels. Agora o
  texto é **geometria**: `dao/ui/hud.hpp` monta quads por glifo a partir de um atlas
  128×32 do font5x7 e os desenha em espaço de tela, com o mesmo código nos dois
  backends.
- Dois recursos novos no renderizador, ambos necessários para overlay:
  `DrawItem::blend` (`Opaque`/`Alpha`, source-over no rasterizador por software e
  segundo pipeline com blending no Vulkan) e `DrawItem::depth_test` (overlay não
  deve ser testado contra a parede que está na frente).
- `Backend::mark_dynamic` resolve o cache de malhas do Vulkan (indexado pelo
  endereço da `MeshData`): o HUD muda de texto a cada quadro, então essa malha é
  sempre reenviada em vez de virar cache velho.
- Defeito encontrado no caminho: a `MeshData` do HUD precisa sobreviver ao
  `resolve()` — o backend só guarda um ponteiro e rasteriza depois. Uma malha local
  de escopo corrompia o quadro (o primeiro glifo de cada linha desaparecia). Agora a
  malha vive no escopo do laço/do frame.
- Verificado nos dois backends: `--offscreen` por software (`hud_fixed.bmp`) e
  `--backend vulkan --offscreen` (`hud_vk.bmp`), ambos com "AREA …/MODE …/EYE …/
  PLAYER …/TARGET …" legíveis e dourado/branco corretos. `DAO_HUD_DEBUG=1` mostra
  viewport, escala e o primeiro vértice do HUD.
- Regressão coberta por `native/tests/hud_tests.cpp` (ctest `hud`): geometria dos
  quads em espaço de tela, caractere fora da fonte, mistura source-over conferida
  pixel a pixel, e overlay ignorando o depth buffer.

### Completed (fase 41.8 — GPU como padrão no jogo)

- `dao-game` passou a iniciar o visualizador com `--present` por **padrão**; o
  caminho por software é o de validação, não o de jogar. `--software` força a CPU.
- Se a janela Vulkan não abrir (driver/compositor), o `dao-game` repete a execução
  no software e diz por quê (`GPU window failed (status N); retrying...`) em vez de
  deixar o jogador sem nada. Verificado com `--viewer /bin/false`, que faz a
  primeira execução falhar de propósito.

### Completed (fase 41.7 — o custo é rasterização; e um modelo protegido não derruba a área)

- Medido com 40 criaturas em 1920×1080 no caminho por software: quadro **19,6 ms**
  sendo **draw 2,81 ms + resolve 15,94 ms** (~51 fps no limite). O `resolve` do
  backend por software é a rasterização: custo proporcional a triângulos e pixels
  cobertos — é exatamente a curva que o usuário viu (5% sem nada na frente, 70% com
  um modelo). Não é conversão nem upload: é desenhar na CPU.
  Para jogar: `--present` (GPU, sem readback) ou `dao-game --gpu`.
- Defeito encontrado ao subir o `--limit`: `house_cat` usa
  `C_CATa_*` de `Addins/dao_prc_cp_2/.../modelhierarchies.erf`, um payload
  **protegido** (bytes começam em `98 45 11 b7`, não em assinatura GFF). O `parse_mmh`
  lançava e a exceção **abortava a área inteira**. Agora cada modelo é lido em
  `try/catch`: o ator é pulado, o total é informado
  (`skipped 1 unreadable model(s): protected addin payload, left opaque on purpose`)
  e a área continua — 57 criaturas carregam, 56 com geometria.

### Completed (fase 41.6 — custo por quadro: cópia desnecessária e loop sem ritmo)

- Diagnóstico do "50% de CPU e temperatura": o loop interativo **não tinha
  limitação** — no caminho por software ele girava o mais rápido que a CPU
  permitisse, e cada quadro passava por uma conversão RGBA→BGRA de 1 M pixels
  (threads por linha) antes do upload da textura.
- Correção 1: a textura passou a ser `SDL_PIXELFORMAT_ABGR8888`, cuja ordem de
  bytes em memória é R,G,B,A (verificado com `SDL_MapRGBA`/`SDL_GetRGBA`, não por
  leitura de render target), então o quadro é enviado **como está** e a passagem de
  conversão foi removida.
- Correção 2: `--fps N` (padrão **60** no software, **0** com `--present`, onde o
  vsync manda); o laço dorme o resto do orçamento em vez de girar.
- Instrumentação: `DAO_FRAME_STATS=1` imprime a cada 120 quadros o tempo do quadro,
  o que foi desenho e o que foi resolve, mais o fps estimado.
- Medido (20 criaturas): 1280×720 → draw 1,34 ms + resolve 1,01 ms, quadro 3,2 ms;
  1920×1080 → draw 2,88 ms + resolve 1,08 ms, quadro 5,6 ms. CPU de 200 quadros caiu
  de 3,01 s (3,0 s antes, com a conversão) para **2,51 s** a 720p; sem limite o
  mesmo trabalho rende ~105 fps a 720p e ~179 fps a 1080p.
- `dao-game --gpu` inicia o visualizador com `--present` (GPU, sem readback).
  Nota registrada: o HUD ainda só é desenhado no caminho por software; em
  `--present` o quadro vai direto para a swapchain.

### Completed (fase 41.5 — fonte própria, HUD e menu com texto)

- O runtime passou a **escrever texto**: `native/include/dao/ui/font5x7.hpp` (5x7,
  avanço 6, `draw_text` e `draw_text_blended`). Antes, o menu só tinha texto porque o
  quadro vinha assado do `menu_shell.py`; agora o HUD e o menu desenham letras.
- `dao-area-view`: HUD com área, modo, quadro, olho, posição do jogador, distância
  viajada e bloqueios, mais a linha de controles; desenhado antes do empacotamento da
  textura, então aparece igual na janela e no `--offscreen`.
- `dao-game`: a escolha de origem virou lista legível
  (`1 HUMAN NOBLE bhn100ar_castle_cousland` …) com a escolha em dourado, no lugar dos
  seis quadrados; o título da janela deixou de ser o único canal.
- Armadilha registrada: `Surface::rgba` é top-down (o `write_bmp` inverte para BMP);
  o primeiro HUD saiu de cabeça para baixo.
- Teste novo `dao-font-tests` (ctest **35**): bits do glifo, dobra de minúsculas,
  avanço por escala, clipping e caractere desconhecido.
- HUD mostra `TARGET <tag> <d> M` da criatura mais próxima do jogador (raio de 12 m).
  Nomes localizados não servem ainda: `bhn100cr_duncan.utc` não tem `FirstName`
  nem `LocalizedName`, então o canal é o `Tag` — sempre presente.

### Completed (fase 41.4 — cabeça de quem usa modelo de corpo único)

- `bhn100cr_duncan` aparecia **sem cabeça**: a linha de aparência dele nomeia um
  modelo de corpo (`nm_bdy_duna`) e o merge do `.mor` (face/olhos/cílios/cabelo/barba)
  estava **dentro** do ramo `appearance->model.empty()`, então quem vinha de modelo
  único nunca recebia cabeça. O `.mor` é independente do corpo ser modular ou inteiro:
  o merge passou a valer para os dois casos. Verificado em `duncan`: meshes
  `nm_bdy_duna_0..3` + `HM_UHM_BASa_0`, `hm_uem_basa_0`, `hm_har_duca_0`,
  `hm_brd_duca_0`, `hm_ulm_basa_0`; render com cabeça e barba, pescoço sem costura.
- Divergência conhecida e registrada: o oráculo Python (`actor_binding.py`) tem o mesmo
  ramo e não tem leitor de `.mor`, então ali esses atores continuam sem cabeça. Fechar
  exige implementar o leitor de `.mor` em Python; por ora a paridade de digest não cobre
  cabeça de morfologia.

### Completed (fase 41.3 — pescoço: a causa era o prefixo de raça)

- "NPCs sem pescoço" medido antes de mexer: cada peça foi medida no espaço do modelo
  e no espaço de mundo (`DAO_ACTOR_BBOX=1`). A cabeça **não** estava deslocada — a
  montagem reproduzia o ativo. `DAO_HEAD_LIFT=0.06` produz vão, não pescoço, o que
  descartou offset escondido.
- Causa real: as peças de corpo usavam só o gênero do `.utc` (`hf`/`hm`), então
  **elfos e anões vestiam roupa humana**. Medido: `hf_cth_comk` topo 1,567,
  `ef_cth_comk` 1,442, `df_cth_comk` 1,311, cabeça élfica 1,372–1,612 → a elfa
  `bhn100cr_iona` tinha 19,5 cm de cabeça dentro do casaco. O humano
  `bhn100cr_father` tinha 10,7 cm e parecia certo, por isso só parte dos NPCs
  denunciava o defeito.
- Correção: prefixo `<raça><gênero>` derivado da aparência (Python `body_prefix`,
  C++ `assemble_body`), aplicado a equipamento, peças nuas e cabeça. Verificado em
  `iona`: peças `ef_*`, topo do casaco 7,529 → 7,404 (mundo), cabeça 7,334 → 7,574,
  pescoço visível no render. `pytest` **425**, `ctest` **34**.
- Ferramentas permanentes: `DAO_ACTOR_BBOX` (limites por peça) e `DAO_HEAD_LIFT`
  (experimento de deslocamento, não correção).

### Completed (fase 41.2 — lançar o visualizador e teclas por scancode)

- `dao-game` chamava `dao-area-view` pelo `PATH` e falhava com
  `sh: dao-area-view: command not found` quando iniciado da raiz do repo. Agora
  resolve o binário **ao lado de si mesmo** (`/proc/self/exe` → `dao-area-view`,
  com `argv[0]` como reserva e `PATH` por último); `--viewer <caminho>` força
  outro. Verificado: `--activate --pick 3 --dry-run` imprime o caminho absoluto
  `/…/native/build/dao-area-view`.
- Teclas de jogo passaram a ser lidas por **scancode**
  (`native/include/dao/input/keyboard.hpp`, `dao::input::effective_key`): o
  `keysym` que o SDL entrega no Wayland chega 0 para letras (setas e modificadores
  resolvem), e tanto o cast de scancode para `SDL_Keycode` quanto
  `SDL_GetKeyFromScancode` dependem do mapa de teclado do compositor. Mapa físico
  é o que interessa para WASD. `DAO_KEY_DEBUG=1` agora imprime também a tecla
  efetiva. Teste novo `dao-input-tests` (ctest **34**) fixa o caso `sym 0 +
  scancode`.
- A confirmação em Wayland real continua sendo do usuário: se as teclas ainda não
  responderem, `DAO_KEY_DEBUG=1` diz se o evento chega e como foi interpretado.
- `read_png` em `src/dao_port/gfx.py` (8 bits, RGB/RGBA, filtros 0–4) com teste de
  ida-e-volta; não havia decodificador de PNG no ambiente e o bake precisava ler o
  próprio quadro.
- Verificado: `SDL_VIDEODRIVER=dummy ./native/build/dao-game <root> --menu
  native/build/menu/title --frames 2 --shot native/build/scratch/game_menu.bmp`
  produz o título com a marca dourada em *New Game* (checagem por imagem;
  headless pelo driver `dummy`, já que a janela real depende da sessão gráfica do
  usuário). `pytest` **424**, `ctest` **33**.

### Completed (fase 42.1 — física: sonda de formas da área)

- `native/tools/dao-physics-probe.cpp` (`dao-physics-probe`) despeja a colisão de
  uma área em JSON, no nível de forma que o Jolt vai consumir: a estática do
  `.opf` (atores com shapes caixa/cápsula/esfera/malha — pose, grupo, dimensões/
  raio/altura e a geometria das malhas) e os `.phy` dos modelos colocados em
  espaço de mundo (meshes com vértices/índices e primitivas). Sem motor.
  `--no-static`/`--no-models` isolam cada fonte, `--vertices` embute os arrays,
  `--pretty` indenta; aceita nome de ambiente, diretório, `.arl` ou `.opf`.
- Digest FNV-1a64 sobre a árvore completa (vértices de malha como float32,
  poses/dimensões como double, caminhos relativos à raiz), comparado com o
  oráculo `native/tools/compare_physics_probe.py`. **Paridade nos 4 cenários**:
  `lak401d` completo `85c14e4479a5b57e`, `--no-static` `d7f0e7428d957d25`,
  `--no-models` `6173570e45f020ea` e `den510c` sem `.opf` `6d5e418e6daf2409` —
  digests e contagens idênticos nos dois lados.
- `lak401d` medido: estática = 246 malhas, 6.128 vértices, 9.589 triângulos,
  1.873 atores (1.668 caixa, 660 cápsula, 16 esfera, 246 malha); modelos =
  2.796 instâncias, 1 ausente (`lak401d_19600_ll`). A sonda junta as duas fontes
  já validadas (`dao-opf-scan`/`dao-area-collision-scan`) no nível de forma, que
  é o que alimenta o Jolt na etapa 2.

### Completed (fase 42.2 — Jolt atrás da interface de física)

- **Jolt Physics vendido** em `native/third_party/JoltPhysics/` (MIT, commit
  `188b780e`, v5.7.0, `LICENSE` preservada; linha em `THIRD_PARTY.md`). O
  `native/CMakeLists.txt` compila só o núcleo: compute/hair/cloth desligado
  (`JPH_USE_VK`/`DX12`/`MTL`/`WGPU`/`CPU_COMPUTE`), profiler, debug renderer,
  instalação, LTO e `-Werror` desligados. Linkado `PRIVATE` a `dao_core` —
  nenhum tipo Jolt vaza na interface pública.
- Interface `dao::physics::World` (`native/include/dao/physics/world.hpp`):
  `BodyDesc` (shape caixa/esfera/cápsula/malha, estático/dinâmico, `Pose`
  mundo Z-up, meias-extensões, raio, altura, densidade, atrito, restituição),
  `add_body`/`remove_body`/`step`/`body_pose`/`body_active`/gravidade/
  `body_count`/`backend_name`. Dois backends: `make_null_world()` (o jogo
  continua nele, sem mudança de comportamento) e `make_jolt_world()`.
- `JoltWorld` (`native/src/physics/world.cpp`): registra alocador/Factory/tipos
  uma vez por processo (`std::call_once`), `TempAllocatorImpl` de 10 MB,
  `JobSystemThreadPool` (núcleos - 1), `PhysicsSystem` com 2 camadas de objeto
  (estático/móvel) e 2 de broadphase; shapes do jogo viram
  `BoxShapeSettings`/`SphereShapeSettings`/`CapsuleShapeSettings`/
  `MeshShapeSettings`; pose row-major vira `Quat` via `Mat44::GetQuaternion`.
  Gravidade padrão Z-up `(0,0,-9,81)`.
- **Armadilha registrada**: `TempAllocatorImpl` como membro com inicializador
  de lista roda **antes** do corpo do construtor, isto é, antes de
  `RegisterDefaultAllocator()` — `AlignedAllocate` ainda nulo, chamada a `0x0`
  (segfault). Corrigido movendo-o para `unique_ptr` criado no corpo, após o
  registro.
- Teste hermético `dao-physics-world-tests` (ctest `physics-world`), sem tocar
  na instalação: backend nulo (ids, contagem, pose inalterada) e backend Jolt
  com uma caixa dinâmica caindo de z=5 sobre um piso-caixa e sobre um
  piso-malha (2 triângulos) — repousa em **1,5 m** (topo do piso 1,0 +
  meia-extensão 0,5) nos dois casos e dorme. **ctest 38/38**, `pytest` 425.

### Completed (fase 42.3 — estática da área no Jolt e queda de caixa)

- `dao::physics::add_collision_scene` / `add_model_collision`
  (`native/src/physics/world_builder.cpp`): convertem a estática do `.opf`
  (meshes locais + pose de mundo da instância, e primitivas caixa/cápsula/
  esfera; caixa **meia-extensão** = dimensões/2) e os `.phy` posicionados
  (meshes já em espaço de mundo, primitivas com pose de mundo) em corpos
  estáticos do Jolt.
- `native/tools/dao-physics-drop.cpp` (`dao-physics-drop`): resolve a área,
  monta o mundo Jolt (5.190 corpos estáticos em `lak401d`: 246 malhas + 2.344
  primitivas do `.opf` + ~2.600 corpos de modelos) e solta uma caixa dinâmica.
- Teste em `lak401d`: a caixa **colide e dorme** no piso plano. Em `(-15, 120)`
  (piso `height_at` = 14,113) a superfície de colisão da caixa fica a **0,2 mm**
  do oráculo; em `(10, 120)` idem (4 mm). O **+5 cm** que sobra do centro é o
  `convex radius` padrão do Jolt (0,05 m, pele de colisão), a ser afinado contra
  o `skinWidth` do PhysX 2.8 numa etapa posterior.
- O ponto `(-11.52, 16.40)` do handoff é uma **rampa** (a caixa escorre e, do
  alto, desliza para fora do mundo); a leitura antiga "piso 1,256 vs 3,83" era
  dois sistemas de coordenadas diferentes — colisão e visual são coerentes
  (fase 39.2 já havia medido). O teste correto é "a caixa repousa no piso de
  colisão", e ele fecha com o `height_at` a menos de 1 cm.
- Teste hermético `test_world_builder` em `dao-physics-world-tests`: cena
  sintética (malha + caixa) e modelo (malha + esfera) viram 4 corpos; a caixa
  cai na malha e para em 1,5. **ctest 38/38**, `pytest` 425.

### Completed (fase 42.4 — controlador de personagem com CharacterVirtual)

- `dao::physics::Character` + `CharacterDesc` (`world.hpp`): cápsula Z-up
  (raio, altura total, posição dos pés, ângulo máximo de rampa, massa) com
  `move(direção, velocidade, dt)`, `position()`, `on_ground()`. `World::
  add_character` nos dois backends: nulo (move cinemático, sempre no chão) e
  Jolt (`CharacterVirtual`).
- `JoltCharacter` (`world.cpp`): a cápsula Jolt é **Y-up**, então roda +90° em
  X para Z-up e desloca o fundo para a origem (a posição do personagem é os
  pés), como no exemplo do Jolt; `mSupportingVolume` aceita contato na esfera
  inferior, `mEnhancedInternalEdgeRemoval`, escada (`mWalkStairsStepUp` 0,4 m)
  e grude-no-piso (`mStickToFloorStepDown` 0,5 m) em Z. Gravidade `(0,0,-9,81)`
  acumulada na velocidade; `ExtendedUpdate` contra a estática.
- **Armadilha 1**: `CapsuleShapeSettings` na pilha passado a
  `RotatedTranslatedShapeSettings` (que vira dono via `RefConst`) corrompe o
  heap — usar `new CapsuleShape`. **Armadilha 2**: a cápsula Jolt é Y-up; sem
  a rotação o personagem deita e atravessa o piso.
- Testes hermético `test_character_null`/`test_character_jolt` (ctest
  `physics-world`): parar de pé no piso (pés em 1,0), parar na parede, subir
  rampa, cair da borda (fica no ar). **ctest 38/38**.
- `native/tools/dao-physics-walk.cpp` (`dao-physics-walk`): caminha o
  personagem na estática real. Em `lak401d`, os pés assentam em **14,11**
  (`height_at` do oráculo) e andam ~4,6 m mantendo-se no chão.
- Falta (próxima etapa): trocar o `WalkGate` (veto por passo) do shell pelo
  `Character` — o nav continua decidindo o que é andável, e a cápsula decide o
  passo físico.

### Completed (fase 42.5 — navegação: rota do nav + passo do CharacterVirtual)

- `dao-physics-walk --to X Y` segue a **rota calculada pelo nav**
  (`NavGrid::parse_from_arl` + `find_path`), waypoint a waypoint, sobre a
  estática real do Jolt. É o "nav decide o que é andável, a cápsula decide o
  passo físico"; o `WalkGate` (veto por passo) do shell fica para a integração
  seguinte, já com o mecanismo provado.
- Medido em `lak401d`: o personagem assenta no piso de colisão (pés a ~0,1 m do
  `height_at`) e segue a rota mantendo-se no chão. Onde a rota cruza uma rampa
  de ~56° (acima dos 45° de `max_slope_angle`) ou um obstáculo de colisão que o
  grid não modela, a cápsula **para** — resultado correto: a colisão real tem
  mais autoridade que o nav grid.

### Completed (fase 42.6 — corpos dinâmicos e empurrão)

- Corpos dinâmicos já existiam (`add_body` com `dynamic=true`); o que faltava era
  provar que o personagem os **empurra**. O `CharacterVirtual` empurra corpos na
  camada `MOVING` (força limitada por `mMass`/`mMaxStrength`); intercalando
  `character->move` e `world->step`, o corpo recebe o impulso e integra.
- Teste hermético `test_character_pushes_body` (ctest `physics-world`): uma caixa
  dinâmica leve (fricção 0,1) é empurrada pelo personagem e anda >0,1 m.
- `dao-physics-walk --push`: cria uma **cápsula dinâmica em pé** (a cápsula
  Y-up do Jolt rodada +90° em X para Z-up, via `pose_from`) à frente do
  personagem e a empurra. Em `lak401d`, a cápsula é empurrada **4,9 m** pelo
  piso plano (14,11 m), com o personagem no chão o tempo todo. É o "cápsula +
  empurrão" do plano; props seguem o mesmo caminho.
- Falta para "física do jogo" (próxima): ligar os **atores reais** (criaturas)
  como cápsulas dinâmicas lendo o `.phy` — e aí confirmar a convenção do eixo
  da cápsula no dado (PhysX é Y-up, orientada pelo quaternion) contra o que o
  jogo espera. **ctest 38/38**, `pytest` 425.

### Active

- Cabeça de `apr_base` `10050` é o **toco de decapitação**
  (`hf_hed_dcp_0.msh`, submesh `HF_HED_DCP_NeckM1`, material `uh_hed_dcp`) e
  fica **fora** da montagem — incluí-la foi um erro meu, corrigido: aparecia um
  coto sobre o rosto. Cabeça viva = **UHM (face) + UEM (olhos) + ULM (cílios)**
  + cabelo, provada por render e implementada em Python e C++
  (`_head_parts` / `assemble_body`).
- Peças nuas agora respeitam cobertura de roupa (`SLOT_COVERAGE`: `rob` cobre
  `arm`/`glv`/`boo`, `arm` cobre `arm`, `cth` cobre `arm`/`glv`): sem pele
  atravessando o tecido no render.
- Arquitetura de render documentada em `docs/native/phase-31-render-architecture.md`:
  hoje só existe rasterizador por software no `dao-view`; o caminho de execução
  é backend Vulkan com GPU skinning, instancing, culling por submesh e
  streaming por sala, mantendo o software como referência determinística. Passo 1 completo:
  `dao::render` (`Mat4`, `MeshData`, `Texture`, `DrawItem`, `Backend`) com
  `SoftwareBackend` (z-buffer, perspectiva-correta, luz por vértice, UV repeat)
  e testes; o `dao-view` desenha pelo backend e o rasterizador antigo foi
  removido — paridade média 0,01/0,00 por canal contra o anterior. Backend **Vulkan** entregue
  (headless, offscreen): pipeline com push constants + UBO, texturas via
  staging, readback host-visível, `dao-view --backend vulkan`; paridade 0 na
  cena sintética e 0,065/255 no corpo montado (cobertura idêntica: 67.240 vs
  67.237 pixels). O z de clip precisou ser codificado (`1 - near/w`); sem isso
  o depth test descartava peças. Malhas residentes (`MeshData*`), UBO dinâmico por draw e cena preparada uma vez;
  custo medido: draw 0,42 ms, resolve 10,6 ms (readback offscreen de 2 MB) contra
  6,8 ms do rasterizador por software no quadro completo. Skinning em GPU
  implementado nos dois backends (4 pesos/vértice, paleta em storage buffer,
  paridade 0 software×Vulkan); `dao-view --gpu-skin` liga a paleta real
  (`skin_matrices`) com índices mapeados pelo palette do submesh: galo animado
  idêntico ao deform em CPU (0 pixels, média 0,000; Vulkan 0/1 e 0,077).
  Detalhes exigidos: sem renormalizar o blend e câmera pelo AABB da pose.
  Instancing entregue (`draw_instanced`, matriz+paleta por instância, um
  `vkCmdDrawIndexed`): paridade 0 com software em 2 instâncias e 64 galos a
  4,6 ms/quadro. Culling por submesh e por instância implementado no draw list (64 instâncias →
  19 desenhadas, 45 descartadas). Correção importante: `_ll` **não** é LOD (0 pares nas duas direções); fase 28
  e 31 atualizadas. Câmera passa a enquadrar a fileira de instâncias (64/64 desenhados, 0
  descartados).
- Desempenho do renderizador Python medido e corrigido: 60 s de 67 s eram
  decodificação DDS (páginas decodificadas duas vezes + digest FNV por pixel).
  `read_dds_bytes(digest=False)` + cache em disco de páginas decodificadas levam
  `menu_shell --mode start` de **45 s para 24 s** (9,4 s com cache), saída PNG
  idêntica. Isto é o oráculo; o runtime é C++.
- `dao-view --assemble` funde malhas de corpo sem normalizar e rotaciona Y-up
  → Z-up: Leliana montada aparece em pé (9.983 vértices / 14.012 triângulos).
  A cabeça (`hf_hed_dcpa_0`) é autorada relativa ao osso `hed` e fica fora do
  lugar com a fusão crua; falta aplicar a transformação de bind por osso.
- Corpo humanoide montado por partes: linhas `Human`/`Dwarf` não têm malha
  única; a cadeia é `Equip_ItemList → .uti (BaseItem/ModelVariation) → tabela
  *_variation.gda (10007/10008/10009) → <hm|hf>_<slot>_<code><suffix>_<n>.mmh`.
  Exemplos verificados: `gen_im_cth_cha_a00` → `hf_rob_chaa` (6 malhas em
  Leliana), `gen_im_arm_bot_lgt_ltr` → `hf_boo_lgta`; Oghren → `hm_boo_hvyd`,
  `hm_arm_hvyd`, `hm_glv_hvyd`. `bodyparts.gda` é a tabela de slots, não de
  peças. Cabeça sai de `apr_base` `10050` (`HED_DCPa` → `hf_hed_dcpa`) e os slots sem
  equipamento usam `naked_variation.gda` (`arm`/`glv`/`boo`, código `nud`).
  Varredura de 120 `.cut`: 318 atores `part-model` montados (4.503 malhas).
  Cabelo/morph facial seguem fora (o `.mor` só traz morph). Porte nativo
  (`VariationTables`/`assemble_body`) incluído no digest: **3156 `.cut`,
  0 divergências**.
- Atores de cutscene vinculados: slots são papel (`MASTER`/`PLAYER`/`HENCHMAN n`/
  câmera, `template` `tools_null`), câmera/shot do filme (`final`, `behind`,
  `Camera 2`), ou tag de objeto. Cadeia implementada: `.utc` (direto ou via
  `Tag → TemplateResRef` da área) → `Appearance Data.Appearance_Type` →
  `apr_base.gda` (`10003`/`10005`/`10006`/`10010`) → `<modelo>_<n>.mmh`.
  `C_DOGa.mao` é XML de material, não lista de malhas. Varredura de 120 `.cut`
  com os objetos de `urn200ar_ruined_temple.are`: 104 atores ligados, 300
  `part-model` (humanoides montados por partes, sem malha única), 23
  `needs-area`, 1 `no-mesh`. A área de cada cutscene é inferida por sobreposição
  de tags contra os 346 `.are` (`cut_area.py`, índice de 11618 tags em ~3 s) e
  as áreas empatadas dão o mesmo template, então os candidatos são fundidos;
  43 `.are` de `Addins/dao_prc_*` são V2.2 e ficam ilegíveis por política.
  Varredura completa: 3698 `.cut`, 39786 slots — 2706 ligados, 15969 papéis,
  10372 `part-model`, 9869 cena, 654 `needs-area`, 96 `no-mesh`, 75
  `unknown-appearance`, 45 `protected-template`, 542 `.cut` V2.2 ilegíveis.
  Porte nativo feito: `ResourceManager::resolve_variant` (variantes `_ll`/
  `_lowlod`/`_m`/`_f`), `dao::world::AppearanceTable` (`apr_base.gda`) e
  `dao::world::bind_actors` + `dao-actors`; `compare_actors.py` compara o digest
  FNV-1a64 C++ com o oráculo: **3156 `.cut`, 0 divergências**.
- Variantes de recurso resolvidas: `_ll` (2.581 `.mmh` + 2.581 `.phy`) e
  `_lowlod` (2.928 `.dds`) **não têm** nome sem sufixo no índice, então só são
  alcançáveis pedindo a variante. `variant_candidates()` ordena do mais
  específico ao genérico e `resolve_variant()` devolve o primeiro existente;
  `native/tools/check_variants.py` varre os 8.090 e fecha com 0 divergências.
  `_m` é quase todo `.fxe` de DLC V2.2 (59.345), fora do escopo por proteção.
- Renderizador de UI: `src/dao_port/gfx.py` decodifica `CFX`→SWF, listas de
  exibição, formas (arestas com `GeneralLineFlag`/`VertLineFlag`) e
  `GfxExternalImage` via atlas. Harness: **2.286/2.461 formas completas (92,9%)**,
  550 polígonos fechados (era 19,3%/33); shape 10 bate com o SVG do FFDec.
  `render_gfx.py` desenha o quadro estático do `mainmenu.gfx` (ornatos laterais +
  fundo). Texto: `parse_edit_text` verificado (4 campos no `mainmenu`, fonte 6),
  `ImportAssets2` → `gfxfontlib.gfx` resolvido, glifos decodificados (offsets
  relativos à tabela de offsets, Y para baixo; `L` 268 pts) e desenho de texto
  validado numa tela de prova. No frame estático não há texto visível (campos
  são markup do widget de login). `DefineSprite` corrigido (moves fazem merge;
  zero `char 0` nos três filmes). FFDec não serve de oráculo de composição: seus
  frames saem como retângulos chapados. O conteúdo do menu (botões/logo) é
  montado por ActionScript 2 em runtime — 92 scripts incl.
  `MainMenu extends Scene` e `ExternalCommands`.
- Fechar a cutscene: associar nós do `.cub` aos atores (modelo vem do template
  de área/objeto, não do `.cut`), câmera `CURV` e reprodução contínua; semântica
  dos ids de trilha, da flag `0x1398` e da ordem dos quatro links do `.cub`.
- Portar `index_cache.py` só se a construção nativa do índice (~0,5 s) deixar de
  ser aceitável.
- Confirmar por observação em runtime (não por análise estática) a ordem de
  busca completa de containers dentro de um pacote e a ativação de
  módulos/Addins, hoje inferidas: 30.767 nomes empatam em camada e `Priority`.
  Corroboração estática (build de recomp de 360, `docs/reverse-engineering/
  phase-21-recomp-cross-check.md`): o conversor de mods insere nomes com
  `emplace` depois de varrer `packages/core/data` e só então `modules/<m>/data`,
  então `packages/core/data` vence `modules` no empate — mas não cobre
  `textures`/`Addins`/camadas, que seguem inferidas.
- Confirmar o tratamento de `_m`/`_f` e `_a`/`_a2`/`_v`; `_ll` já verificado
  como nome distinto (não é LOD: 0 pares).
- Confirmar a prioridade entre `modelhierarchies.erf` de módulos/DLCs com o
  mesmo nome `.phy` e verificar essa ordem no runtime nativo.
- Confirmar por observação a ordem de merge das talk tables (módulo, pacote,
  Addin) e a escolha entre base e `_f`; hoje duplicatas divergentes viram
  `conflict` em vez de um vencedor assumido.

### Blocked

- Push remoto será feito manualmente pelo usuário; o agente não deve tentar
  autenticar ou executar `git push`.
- Análise estática de código está bloqueada: `.text` tem entropia 7,997 em
  todos os blocos e o entry point fica em `.bind`, que copia 776 bytes para a
  pilha e decifra antes de executar. É o invólucro de DRM da Steam (CEG); ver
  `docs/reverse-engineering/phase-8-executable-protection.md`.
- As buscas negativas por `ARL`/`NAVI`, por labels GFF4 3086–3120 e por xrefs
  do pool de atributos são consequência dessa cifragem, não ausência de código.
- Retomar análise de código exige dump da imagem decifrada de um processo em
  execução (Windows/Wine) ou observação em runtime; ambos dependem do usuário.
- Semântica completa de `State`, autorização e flags de proteção V2.2 ainda
  desconhecida para o runtime.
- Os 52 `.are` de `designerareas.erf` em containers V2.2 pertencem a Addins de
  DLC criptografado: todos os 346 containers V2.2 têm flags `0x21`
  (criptografia `2`, sem compressão) e os payloads não são zlib nem GFF
  legível. Sem a chave de DLC, continuam fora do leitor de áreas; não tentar
  quebrar a proteção. O índice de templates também tem 868 vencedores `.utc`,
  `.utp`, `.utt` e `.utm` em V2.2; eles são pulados sem ler nem descriptografar.

Movimento inicial: `dao-walk` anda sobre o nav grid (`yaw 0` → 32 m livres;
`yaw −π/2` → bloqueado a 2,72 m; `yaw π` → 29,28 m com 17 passos bloqueados).
Armadilha: slide com `cos(π/2)` andava 4e-6 m e contava como progresso — limiar
agora é 0,1% do passo. Altura por célula (`3093`) ainda sem semântica provada.

Viewer controlável: `dao-area-view --interactive` (SDL2) anda com WASD sobre o nav
grid (1,6 m/s, célula de destino precisa ser caminhável), câmera em terceira pessoa
a 6 m. Verificado sem display via `SDL_VIDEODRIVER=dummy`: 60 quadros, 0,29 m,
final `(0.69, −10.76)`; `--frames`/`--auto-forward`/`--offscreen` para teste.
Backend software custa ~1,5–2 s por quadro na grade completa → uso real exige
swapchain Vulkan (backend Vulkan hoje é offscreen apenas). Quadro interno perto de
`(0.53, −11, −3.83)` não tem piso contínuo — investigado: as 30 `.rml` não têm
piso ali (42 modelos contêm o ponto, todos decorativos de `lak401d_0.rml`;
`lak401d_0_ll` é shell **vazio**: `6005` vazio, `6306` sem filhos). Lacuna de
dado (terreno por outro sistema?), não bug de carregamento.

`--backend vulkan` no viewer de área **agora bate com o software**: quadro
completo 54,6% → **0,3%** de pixels diferentes, e por lote `tvi_master` 44,8% → 0,4%,
`snowpack` 21,1% → 0,1%. O "defeito da GPU" era o rasterizador **software**, que no
caminho texturizado multiplicava pelo `tint` e esquecia o `light` (o shader aplica
`base * in_light`). Resíduo: `alpha_test` (só o software descarta alfa) e
`item.tint` (o Vulkan usa só `item.colour`).

Viewer interativo na GPU: `--interactive --backend vulkan` apresenta via textura SDL
(sem swapchain). Buffers de malha agora ficam **cacheados entre quadros**:
`begin_frame` caiu de ~5,8 ms para 0,01 ms; `resolve` (readback) 2,46 ms a 480×360.
Câmera interativa agora usa `--distance` (antes fixa em 6 m, entrava na parede).

`--present`: janela Vulkan real (swapchain + blit + present FIFO). Verificado sob
**Xvfb/X11** (captura de tela com geometria renderizada; ~5 ms/quadro a 640×480 sem
vsync). Pendente: exercitar no WSI Wayland do desktop, e recriar swapchain em
resize de forma mais ampla (hoje só em `VK_ERROR_OUT_OF_DATE_KHR`).

Órbita da câmera corrigida: a fórmula ainda era Z-up (plano x/y, altura z) num
espaço Y-up, então as setas laterais subiam/desciam a câmera em elipse. Agora
`eye = (t.x − d·cosP·sinY, t.y + d·sinP, t.z + d·cosP·cosY)`; altura constante
verificada em 4 yaws; pitch limitado a ±1,35 rad. Usuário confirmou 120 fps a
1080p com `--present` antes desta correção.

Câmera livre: `--fly` (ou tecla `F`) desacopla a câmera do jogador — WASD na
direção do olhar, Q/E desce/sobe, Shift 4×, botão direito + mouse gira. Verificado
headless: 600 quadros de `--auto-forward` movem a câmera paralela ao vetor de visão
(`(-7,61,14,76,-64,19)` → `(-3,95,12,39,-69,54)`).

Entrada de teclado corrigida: rotação por estado (não por auto-repeat), `D`/`F`
usavam a variável errada, yaw invertido, strafe `(cos yaw, 0, sin yaw)` e sinais do
mouse. WASD "não fazia nada" no modo walk porque a célula do salão não é
caminhável — `F` (agora funcionando) alterna para a câmera livre.

Teclado no Wayland: o SDL do usuário entrega setas/Tab/numérico mas **não letras**
(keysym não resolvido). Movimento passou a ser lido de `SDL_GetKeyboardState` por
scancode, e `Tab` alterna fly/walk; `SDL_VIDEODRIVER=x11` é a solução quando as
letras não chegam (verificado em Xvfb).

Filtragem GPU: mipmaps gerados por blit + sampler trilinear com anisotropia até 8
(antes: nearest, 1 mip, `maxLod = 0` → texturas fervilhando ao andar).
`DAO_VK_NEAREST=1` mantém o modo exato dos testes de paridade (diferença medida
entre os dois modos: 15,3% dos pixels).

**Conhecido, adiado**: no Wayland o SDL não entrega keysym de letras/espaço (só
setas, Tab, numérico e modificadores); não é bug do viewer — `SDL_VIDEODRIVER=x11`
funciona. Movimento já usa scancodes para reduzir o impacto.

Piso cintilando: **causa achada** — `Tvi_DomeFloor_1_0` (z 0,00..0,18) e
`Tvi_DomeFloor_2_0` (z −0,20..0,00) no mesmo lugar: face de baixo de um e de cima do
outro coplanares em z=0. Faltava **backface culling**. Agora ligado por padrão nos
dois backends (GPU: frontFace CW + CULL_MODE_BACK; `DAO_CULL=0` desliga): disputa
cai de 1600 → 33 pixels e software×Vulkan fica em 0,29%.

Culling global **revertido** (o nível mistura winding: o piso sumia). Ficou:
modelos empilhados no mesmo XY descem 1 mm → disputa 1600 → 558 pixels; falta o par
restante (mesmo material, placements diferentes). Culling agora é opt-in.

Histórico:: confirmado como disputa de profundidade (some com
`DAO_VK_NODEPTH=1`). Já: remoção de **21 placements duplicados** (mesmo arquivo +
posição + orientação) e viés de profundidade opcional por draw
(`DAO_VK_DEPTHBIAS=1`). Reversed-Z e tie-break `GREATER_OR_EQUAL` foram medidos e
descartados. Falta identificar o par exato de pisos (pedir coordenadas ao usuário).

## Next Move

Prioridade atual: **física**, etapa a etapa do plano em
`docs/native/phase-42-fisica-e-estado.md`. Etapas 1–3 (sonda, Jolt atrás de
`dao::physics::World`, estática da área no Jolt) prontas; falta o personagem.

1. ~~**Etapa 2 — Jolt atrás de `dao::physics::World`.**~~ **feito** (fase 42.2).
2. ~~**Etapa 3 — estática da área no Jolt.**~~ **feito** (fase 42.3):
   `dao-physics-drop` solta uma caixa em `lak401d` e ela dorme no piso de
   colisão a <1 cm do `height_at` do oráculo (`.opf` + `.phy`, não o `NxuStream`
   do `.arl`, que é redundante e ainda não decodificado).
3. **Etapa 4 — controlador de personagem.** Trocar o veto por passo pelo
   `CharacterVirtual`, mantendo o nav como fonte de "é andável"; teste: subir
   rampa, não atravessar parede, ficar de pé no piso.
   **Motor feito (fase 42.4):** `Character`/`add_character` + `JoltCharacter`
   (cápsula Z-up), testes hermético de rampa/parede/borda e `dao-physics-walk`
   na estática real. **Navegação feita (fase 42.5):** `dao-physics-walk --to`
   segue a rota do `find_path` com o `CharacterVirtual`. **Falta:** trocar o
   `WalkGate` do shell pelo `Character`.
4. **Etapa 5 — corpos dinâmicos por ator** (cápsula + empurrão), depois props.
   Ajustar o `convex radius` (0,05 m do Jolt) contra o `skinWidth` do PhysX 2.8.

Ordem recomendada (fase 39, histórico):

1. **`.phy` — completar a semântica (o leitor já existe).** `phy_scene.py` decodifica
   a árvore GFF4 e o payload PhysX `NXS`/`MESH` com testes. Falta ler o que o schema
   do engine nomeia e hoje ignoramos: grupo de colisão (`0x1865`), máscara de
   colisão (`0x17af`–`0x17b6`, `0x1885`, `0x1897`, `0x18a1`), `allowEmitterSpawn`
   (`0x1864`), `fadeable` (`0x186c`) e volume do objeto (`0x185d`); depois usar o
   grupo para filtrar colisão. Divergência aberta a resolver antes: DAODecomp rotula
   4 = malha e 5 = heightfield, mas em 1.200 `.phy` de base **não existe tipo 4** e o
   payload `6077` só aparece em tipo 5. Contar como `skipped` os `.phy` de `Addins/`
   com payload protegido (`e3 d2 2f 9a`).
2. **Semântica de material, não nome.** Ler a semântica do `.mao` e aplicar
   `punchthrough` (alpha test), `hair`/`MultipassHair` (passe extra de fios),
   `transparent`/`additive` (blend), `LowLOD`, `terrain`, `occluder` como regras do
   engine. Isso substitui as heurísticas de nome (inclusive `--interior`) e é o
   caminho correto para a cintilação de piso: as faces internas de slabs
   empilhados (`Tvi_DomeFloor_1_0` z 0,00–0,18 sobre `_2_0` z −0,20–0,00) são
   descartadas por semântica, não por culling global — que já foi testado e
   **apagou o piso** porque o nível mistura winding.
3. **Colisão no modo `walk`/`fly`.** Trocar o teste de célula caminhável por
   varredura de formas do `.phy` (caixa/esfera/cápsula primeiro, malha cozida
   depois), mantendo o nav grid como fallback e informando qual dos dois recusou o
   passo.
4. **VM de scripts.** Decoder `NCS` + tabela de opcodes (NWScript `0x01`–`0x2D` e
   extensões DAO `0x2E`–`0x39`: `WaitFor`, `WaitUntil`, arrays, `Stop`,
   `SetWaitTimeout`). Efeitos colaterais de `SHRIGHTII`/`USHRIGHTII` estão
   documentados no oráculo (arredondamento para zero e `sar` com sinal).
5. **Personagem controlável por modo** (`GameModeExplore`): estado de modo +
   entrada + câmera de terceira pessoa sobre a colisão real; depois
   `GameModeDialog`/`GameModeCutscene` reaproveitando o que já existe de `.dlg`/`.cut`.
6. **Infraestrutura de verificação (antes do próximo leitor).** Adaptação do
   fnv_decomp: `oracle/manifest.json` (leitor → arquivo → amostra do corpus →
   digest FNV-1a → contagens → ordem), conjunto de digests de base e tabela de
   progresso com denominador por subsistema (artefatos e bytes). O "binário fixo"
   que o fnv_decomp usa é, aqui, o oráculo Python congelado — fabricá-lo primeiro
   é o que permite que todo merge só precise ser idêntico ao baseline.
7. **Precedência de recursos, re-medida.** Aplicar a regra do engine
   (`/patch` = `0x40000000|n`, `/override` = `0x40000000|(n+499)`) e re-rodar o
   sweep dos nomes empatados; só então decidir se a ordenação muda.
8. **VM de scripts com as 863 assinaturas** (xoreos `function_tables.h`) e a
   tabela de opcodes (DAODecomp `VMOpcodes.h`), incluindo `WaitFor`/`WaitUntil`/
   arrays e os detalhes de `SHRIGHTII`/`USHRIGHTII`.

Itens anteriores (fase 38 e antes, mantidos como histórico):

## Next Move (anterior)

Estado curto: o mundo já se monta a partir dos dados — containers → GFF →
área/objetos → aparência → corpo → materiais/texturas → backend — e existe um
quadro de área com creatures texturizados, eretos e com rosto. O que falta é
**animar/deformar esses atores**, **props** e o **tint de cabelo**.

Ordem recomendada:

1. **Skin por ator na cena de área.** `dao-view --gpu-skin` já aplica a paleta
   real (`skin_matrices`) com índices mapeados pelo palette do submesh e bate
   0,000 contra o deform de CPU; falta o `dao-area-view` manter esqueleto+skin
   por ator e escolher uma pose (bind por enquanto, depois `.ani`, depois
   clip de cutscene). Armadilhas já conhecidas: o blend **não** renormaliza e a
   câmera/culling precisam considerar a pose.
2. ~~**Props (`placeable`)**~~ **resolvido** (fase 35). O `.utp` é GFF3
   `UTP V3.28` e `Appearance` indexa **`placeable_types.gda`** (GFF4, 527
   linhas, 525 com modelo): `10005` id, `10006` nome, `10008` modelo **já com
   sufixo de variante** (`PLC_LrgWdDrR_01_0`), `10009` `.anb`. `dao-area-view
   --props` desenha portas/baús/braseiros; paridade C++×Python 64/64 na área de
   teste. Enquadramento automático já considera os props (raio de 10 do alvo); pendente
`.anb` sem animar.
3. **Mãos: existem como malha.** Render isolado de `hm_cth_comc_0` mostra **mãos
   modeladas** com dedos nas pontas das mangas, em tom pálido. Isso derruba a hipótese
   antiga de "mãos só pintadas no atlas": a geometria está lá. Falta medir o texel em
   `pm_cth_comc_0d.dds` nas UVs desses vértices para saber se o defeito é nosso ou se o
   dado espera um tint de pele. Quadro em `native/build/scratch/cth.bmp`.
4. **Reverificação por render (chantry, 13 criaturas)**: cabelo **renderiza** (cinza,
   visível na nuca) e perna × bota está **resolvida**; as **mãos continuam claras**,
   sem tom de pele — o motivo segue o registrado: nesses trajes as mãos são pintadas
   no atlas da roupa, e o tint por material recoloriria o tecido. Quadro em
   `native/build/scratch/hands_check.bmp` (+ recorte `hands_crop.png`).
5. **Cor de cabelo.** `pn_har_all` usa `mml_tPackedTexture` + `mml_tTintMask`
   (sem `mml_tDiffuse`); o alpha cutout já está ligado
   (`HairAlpha.mat`/`Eyelash`), falta multiplicar pelo tint do preset `.mop`
   (campos `23001`/`23022`).
4. Suspeita registrada para fechar: a troca de eixos `(x,-z,y)` do
   `dao-area-view` foi escolhida por render e pode estar compensando a
   convenção do quaternion em `placement_matrix`. Um objeto com giro conhecido
   e face frontal distinta resolve isso numa imagem.

5. ~~**Geometria de nível**~~ **primeiro quadro pronto** (fase 36):
   `dao-room-view --env <env>` lê os `.rml` de `core/env/<env>/<env>.rim` e
   desenha o cenário. Medido em `kcc000d`: 359 salas, 2.866 modelos, 33 sem
   malha, 4.516.214 vértices, 5,07 s (1200×800, sem textura). Ambiente
   descoberto: o `.are` traz `Layout` (não `RoomList`) — o templo usa
   **`lak401d`**. `dao-area-view --rooms` já desenha atores + props + cenário no
   mesmo quadro (30 salas, 2.765 modelos, 212 malhas únicas, 1,87 s a 1000×700 — cache de
geometria cortou 12,4 s → 1,87 s). **Nav grid decodificado** (fase 37): o ARL traz `3020 -> 3110` com
   `405 x 598` células de 0.5 m, clearance 2.1, `base (-85.83,-41.33,41.25)`,
   `normal (0,0,1)`; flags por célula (`10` = 178.220, `1` = 43.567, `9` = 20.403), room id
   e link, mais física estática. Células com sala: **67.001 de 242.190**;
   `flag==1` (43.567) é subconjunto das células de sala — 23.434 células de sala
   têm flag `10`, e a diferença não está explicada. O genitivi está em célula
   caminhável (`172,60, room 5`) — logo o ponto é alcançável e o que falta ali é
   malha de piso, não walkability. Resolvido: o id `3114` é **região**, não sala —
   o grid usa `{0,1,5,6,11,15}` e a região 5 cobre 34.032 células na sala 13885,
   9.447 na 8, etc.; join espacial cobre 67.001/67.001 células. Oráculo em `src/dao_port/nav_grid.py` (11 testes) e port em
   `dao::world::NavGrid` (`native/src/world/nav_grid.cpp`), com
   `dao-nav-dump` + `native/tools/compare_nav.py` para paridade por digest
   (`lak401d`: 405x598, walkable 67001, digest `4c9fa44690b1b929` nos dois
   lados). Sweep das 158 `.arl` de `core/env`: 157 com grid e digest
   idêntico C++×Python, 1 sem navegação (`den510c.arl`, sem `3020`; os dois
   leitores concordam). Doc em `phase-37-navigation.md`.
   `dao-area-view` já usa o grid: `nav 405x598 walkable 79/79` na área do templo
   (todos os creatures em células caminháveis).

Corrigido o "vidro quebrado" das vistas internas: o rasterizador agora
   **recorta no plano próximo** (`w > 1e-3`) antes de rasterizar — sem isso,
   triângulos que cruzam a câmera pintavam a tela inteira. `--eye` põe a câmera
   no ator. `--room-radius R` já faz culling por distância
   (2.765 → 40 modelos com R=25; 1,87 s → ~1,07 s). `--at x y z` (ponto de vista livre) e culling ancorado nele. Câmera canônica (`look_at` + perspectiva, up `+Z`) substituiu a projeção
   manual; dois bugs reais corrigidos no caminho: ordem `view * projection`
   (era `projection * view`, 0 fragmentos) e `m[15]` da perspectiva (identidade
   deixava `w = -z + 1`). Agora desenha (81.144 triângulos, 1,39 M fragmentos,
   1,17 M pixels), mas a vista de perto ainda sai em faixas planas — câmera
   provavelmente dentro de uma superfície grande; aberto. Achei e corrigi um defeito real: modelos de sala com extensão
   degenerada de ~3,46e9 unidades (`prp_collision_wall`, `fxe_*`) envolviam a
   câmera e produziam as "faixas planas"; agora são descartados (diagonal >
   5.000). Materiais de sala resolvem (11/13 com difusa). `BLK_Master`/`black` são
   materiais de **bloqueio sem textura** (`BLK_Master.mao` tem lista de texturas
   vazia) e passaram a ser descartados (escape `DAO_SHOW_BLOCKOUT=1`). Vista de
   área inteira/overhead é a confiável; enquadramentos internos seguem abertos.
   Corrigido: `--at` estava em espaço de área e o renderer em espaço trocado;
   o mapeamento certo é `(x, z, -y)`. Três bugs de câmera corrigidos no total:
   `m[15]` da perspectiva (identidade deixava `w = -z+1`), ordem do produto
   (`projection * view`, pois o rasterizador é coluna-vetor) e eixo up (**+Y**,
   não +Z — com +Z o personagem saía deitado). Verificado: personagem em pé e
   texturizado a 5 unidades; área coerente de cima. Em `(-16,44,1.5)` só existem
   malhas de neve/terreno isoladas — é o dado do `lak401d`, não falha de render.
   **Primeiro quadro legível do templo**: `--at 3 79.7 6.4 --distance 70 --pitch
   0.5` (sala `lak401d_15030`, 463 modelos) mostra piso com medalhão, colunas,
   arcos e frisos; neve/gelo de props externos ainda cobre parte da vista — `--interior` filtra
   por nome (`snow`, `icicle`, `treeline`, `fxe_`, `snowpack`) e reduz
   463 → 266 modelos, desobstruindo medalhão e capitéis Flag `3109` exposta como `RoomModel.flag` (Python+C++) e novo
   `--exclude-flag 2` (dirigido por dado: tira FX/neve/tapeçaria, mantém
   arquitetura) — `models 463 → 255` com `--interior --exclude-flag 2`. Filtro
   por nome segue disponível (heurística **justificada por dados**: RML/ARL/ARE não têm campo de
   interior; a flag `3109` só distingue 0/2 e o valor 2 cai em FX/neve/tapeçaria,
   não em "externo").
   Tentativa de usar câmera de `.cut` como oráculo: 0 de 400 cuts casam com tags
   do templo (atores de cutscene não usam `urn200cr_*`), então esse atalho não
   existe; o vínculo é por `CutActor.tag`/`index`. Ferramentas de
   diagnóstico já disponíveis: `--yaw`, `--pitch`,
   `--exclude <substr>` e contadores `raster triangles/fragments/drawn` sob
   `DAO_AREA_DEBUG=1`. Pendente: piso do interior (vazio no chão em `lak401d`), culling por
   frustum e decidir o winding de `DAO_CULL`.

6. **Física estática** (fase 38): o blob `3745` do ARL é **PhysX NxuStream**
   (magic `NXUSTREAM`)** — 1.062.929 bytes em `lak401d`, com tamanho total e
   contagem (`0x67`=103) no cabeçalho. Não é lista de triângulos e não dá para
   tratar como colisão sem ler o stream. Provável fonte do piso sólido que falta
   naquela sala. Tabela de objetos já decodificada (`ef cd ab 00` + tipo + tamanho +
`67 45 23 01` + nome): **2.367 registros** — 1.873 `Actor_#`, 246
`TriangleMesh_#`, 246 `Box`/`Capsule`, 1 `Scene_0`, 1 `Physics`; colisores
nomeados por malha (`ColNWBox_TVI_smwall_01_0_#`). Oráculo em `src/dao_port/physics_stream.py` (8 testes) valida 2.367
registros; nomes falsos do marcador são filtrados por padrão ASCII. Próximo
passo: extrair vértices/índices de um `TriangleMesh`.

Depois disso: cutscene jogável (nós↔atores, câmera `CURV`), `.ncs`, física,
IA/combate.

Movimento inicial: `dao-walk` anda sobre o nav grid (`yaw 0` → 32 m livres;
`yaw −π/2` → bloqueado a 2,72 m; `yaw π` → 29,28 m com 17 passos bloqueados).
Armadilha: slide com `cos(π/2)` andava 4e-6 m e contava como progresso — limiar
agora é 0,1% do passo. Altura por célula (`3093`) ainda sem semântica provada.

Viewer controlável: `dao-area-view --interactive` (SDL2) anda com WASD sobre o nav
grid (1,6 m/s, célula de destino precisa ser caminhável), câmera em terceira pessoa
a 6 m. Verificado sem display via `SDL_VIDEODRIVER=dummy`: 60 quadros, 0,29 m,
final `(0.69, −10.76)`; `--frames`/`--auto-forward`/`--offscreen` para teste.
Backend software custa ~1,5–2 s por quadro na grade completa → uso real exige
swapchain Vulkan (backend Vulkan hoje é offscreen apenas). Quadro interno perto de
`(0.53, −11, −3.83)` não tem piso contínuo — investigado: as 30 `.rml` não têm
piso ali (42 modelos contêm o ponto, todos decorativos de `lak401d_0.rml`;
`lak401d_0_ll` é shell **vazio**: `6005` vazio, `6306` sem filhos). Lacuna de
dado (terreno por outro sistema?), não bug de carregamento.

`--backend vulkan` no viewer de área: roda e grava quadro, mas **não é
equivalente** ao software. Bisseção por lotes (`DAO_MAX_BATCHES`): até 32 lotes
diff 1,3–1,4%; 34 → 21,5% (erro de cor); 36+ → 54,6% e lit cai ~15k (geometria
sumindo). Causas: (1) descriptor set por draw sem textura — corrigido com
`white_set_`; (2) **`VkBuffer` de instâncias criado por draw e nunca liberado** —
falta arena com offset (mesmo padrão do UBO dinâmico). Corrigido: arena de instâncias, reset de `uniform_slot_`/cursor de paleta por
frame (antes o UBO wrapava em ~13 frames e a paleta era escrita sempre no offset
0) e `white_set_` cacheado. **Divergência é por lote, não por contagem**: `snowpack` sozinho = 21,1%
(`trashpile`, `prp_pot01` = 0,0%); teste sintético com 64 draws e texturas 256²
passa com diferença 0. Por lote isolado: `tti_master` 0,0%, `trashpile`/`prp_pot01` 0,0%,
`snowpack` 21,1% (só cor, cobertura igual), `tvi_master` 44,8% com **16k pixels a
menos** (geometria cortada — suspeita de clipping de plano). z-fighting foi
testado e descartado (quads coplanares empatam igual nos dois backends).
`vkAllocateDescriptorSets` não falha. Próximo passo: repro sintético em
`native/tests/vulkan_render_tests.cpp`. Software segue referência.

Rasterizador software **paralelo por faixas de scanline** (`resolve` projeta uma vez
e distribui as faixas entre `hardware_concurrency()` threads): 1024×768 com 40
lotes cai de **62,6 ms → 24,7 ms** de raster; saída **byte-idêntica** entre 1 e 12
threads (verificado com `cmp`). Escalas: `DAO_SOFTWARE_THREADS`, timing em
`DAO_SOFTWARE_TIMING`. Loop interativo 640×480, 40 quadros: 2997 ms → 2466 ms
(resto é build da cena). Depois: projeção paralela, culling por bbox de tela por
faixa, `1/w` cacheado e empacotamento ARGB paralelo → raster 640×480 de
**32,0 ms para 13,5–16,4 ms**, saída byte-idêntica (640×480 e 800×600). Binning por triângulo foi tentado e **é mais lento** (36,0 ms serial / 21,5–23,8
paralelo) — revertido com o número registrado. Pool **persistente** implementado (round-robin, sem lock no loop): 640×480 cai de
31,0 ms (1 thread) para **14,0–15,1 ms** (12), contra 15,4–16,6 com spawn por
quadro; saída byte-idêntica. Resta binning só para itens grandes ou tiles.

Viewer interativo na GPU: `--interactive --backend vulkan` apresenta via textura SDL
(sem swapchain). Buffers de malha agora ficam **cacheados entre quadros**:
`begin_frame` caiu de ~5,8 ms para 0,01 ms; `resolve` (readback) 2,46 ms a 480×360.
Câmera interativa agora usa `--distance` (antes fixa em 6 m, entrava na parede).

`--present`: janela Vulkan real (swapchain + blit + present FIFO). Verificado sob
**Xvfb/X11** (captura de tela com geometria renderizada; ~5 ms/quadro a 640×480 sem
vsync). Pendente: exercitar no WSI Wayland do desktop, e recriar swapchain em
resize de forma mais ampla (hoje só em `VK_ERROR_OUT_OF_DATE_KHR`).

Órbita da câmera corrigida: a fórmula ainda era Z-up (plano x/y, altura z) num
espaço Y-up, então as setas laterais subiam/desciam a câmera em elipse. Agora
`eye = (t.x − d·cosP·sinY, t.y + d·sinP, t.z + d·cosP·cosY)`; altura constante
verificada em 4 yaws; pitch limitado a ±1,35 rad. Usuário confirmou 120 fps a
1080p com `--present` antes desta correção.

Câmera livre: `--fly` (ou tecla `F`) desacopla a câmera do jogador — WASD na
direção do olhar, Q/E desce/sobe, Shift 4×, botão direito + mouse gira. Verificado
headless: 600 quadros de `--auto-forward` movem a câmera paralela ao vetor de visão
(`(-7,61,14,76,-64,19)` → `(-3,95,12,39,-69,54)`).

Entrada de teclado corrigida: rotação por estado (não por auto-repeat), `D`/`F`
usavam a variável errada, yaw invertido, strafe `(cos yaw, 0, sin yaw)` e sinais do
mouse. WASD "não fazia nada" no modo walk porque a célula do salão não é
caminhável — `F` (agora funcionando) alterna para a câmera livre.

Teclado no Wayland: o SDL do usuário entrega setas/Tab/numérico mas **não letras**
(keysym não resolvido). Movimento passou a ser lido de `SDL_GetKeyboardState` por
scancode, e `Tab` alterna fly/walk; `SDL_VIDEODRIVER=x11` é a solução quando as
letras não chegam (verificado em Xvfb).

Filtragem GPU: mipmaps gerados por blit + sampler trilinear com anisotropia até 8
(antes: nearest, 1 mip, `maxLod = 0` → texturas fervilhando ao andar).
`DAO_VK_NEAREST=1` mantém o modo exato dos testes de paridade (diferença medida
entre os dois modos: 15,3% dos pixels).

**Conhecido, adiado**: no Wayland o SDL não entrega keysym de letras/espaço (só
setas, Tab, numérico e modificadores); não é bug do viewer — `SDL_VIDEODRIVER=x11`
funciona. Movimento já usa scancodes para reduzir o impacto.

Piso cintilando: **causa achada** — `Tvi_DomeFloor_1_0` (z 0,00..0,18) e
`Tvi_DomeFloor_2_0` (z −0,20..0,00) no mesmo lugar: face de baixo de um e de cima do
outro coplanares em z=0. Faltava **backface culling**. Agora ligado por padrão nos
dois backends (GPU: frontFace CW + CULL_MODE_BACK; `DAO_CULL=0` desliga): disputa
cai de 1600 → 33 pixels e software×Vulkan fica em 0,29%.

Culling global **revertido** (o nível mistura winding: o piso sumia). Ficou:
modelos empilhados no mesmo XY descem 1 mm → disputa 1600 → 558 pixels; falta o par
restante (mesmo material, placements diferentes). Culling agora é opt-in.

Histórico:: confirmado como disputa de profundidade (some com
`DAO_VK_NODEPTH=1`). Já: remoção de **21 placements duplicados** (mesmo arquivo +
posição + orientação) e viés de profundidade opcional por draw
(`DAO_VK_DEPTHBIAS=1`). Reversed-Z e tie-break `GREATER_OR_EQUAL` foram medidos e
descartados. Falta identificar o par exato de pisos (pedir coordenadas ao usuário).

## Next Move (anterior)

Colocar vários atores de uma área ao mesmo tempo: ler os creatures colocados,
resolver `TemplateResRef` → `.utc` → aparência → partes, montar cada corpo e
desenhá-los com as matrizes de colocação (instancing por malha repetida,
culling por ator). O caminho de dados já existe (`bind_actors`,
`assemble_body`, `placement_matrix`); falta um `dao-area-view` que una os três.

Esqueleto, skinning e deformação de **bind** prontos e validados. Animação de
**32 bits resolvida**: o decoder lia os três campos de 10 bits de baixo para
cima; a regra correta (fonte: ThedasIO, `ani/description.py:decode_quat32`) é
lê-los de cima para baixo (bits 22/12/2), escala `(campo-512)/(sqrt2*511)`,
índice nos 2 bits baixos nomeando a componente omitida (reconstruída positiva) e
renormalização. Feito em Python e C++. `root`/`neck01` deixaram de saltar ~180°;
`c_chicken.wkf` renderiza um frango íntegro com a perna balançando; `p.ani`
segue exato; `compare_animation.py` 0 falhas; regressão em
`test_decode_field_order_high_to_low`. Detalhes em
`docs/native/phase-22-animation.md`.

Animação **64 bits também resolvida** (humanoides, `kind=4`, 21/21/20 bits, e o
variante de 48 bits `kind=3`), em Python e C++, com paridade de clipes
(`unsupported_64` = 0) e clipes de pose humanoides suaves.

Próximo passo: `.cut` estrutural **pronto** (Python+C++, 3.156 checks, 0
divergências, curvas `CURV` decodificadas), `.cub` **pronto** (blend tree) e
`.dlg` **pronto** (1.754 checks, digest idêntico) e GUI **inventariada** (68
`.gfx` Scaleform, `CFX`+SWF, 38.459 tags; sem `.bik`/áudio indexados).
A seguir: renderizar um quadro do `mainmenu.gfx` (formas/sprites/texto/atlas).
Depois ordem de merge das talk tables, escolha base/`_f` e ordem de
busca de containers (as duas últimas corroboradas estaticamente, ver
`docs/reverse-engineering/phase-21-recomp-cross-check.md`).

As hipóteses abertas — ordem de busca dentro do pacote, ativação de módulos,
`_ll`/LODs, `AreaGridData` — ficam para confirmação por observação em runtime.
Se a análise de código for retomada, o primeiro passo é um dump da imagem
decifrada, não novas buscas no arquivo em disco.

## Relevant Files

- `src/dao_port/content_catalog.py`
- `src/dao_port/resource_inventory.py`
- `src/dao_port/resource_container.py`
- `src/dao_port/resource_index.py`
- `native/CMakeLists.txt`
- `native/include/dao/bytes.hpp`
- `native/include/dao/content/campaign.hpp`
- `native/include/dao/content/catalog.hpp`
- `native/include/dao/content/container.hpp`
- `native/include/dao/content/resource_index.hpp`
- `native/include/dao/content/resource_manager.hpp`
- `native/include/dao/content/talk_table.hpp`
- `native/include/dao/content/talk_table_set.hpp`
- `native/include/dao/gff3/gff3.hpp`
- `native/include/dao/gff4/gff4.hpp`
- `native/include/dao/hash/fnv1a.hpp`
- `native/include/dao/json/writer.hpp`
- `native/include/dao/physics/pose.hpp`
- `native/include/dao/runtime/runtime.hpp`
- `native/include/dao/physics/phy_scene.hpp`
- `native/include/dao/physics/opf_scene.hpp`
- `native/include/dao/xml/xml.hpp`
- `native/include/dao/world/area_layout.hpp`
- `native/include/dao/world/area_objects.hpp`
- `native/include/dao/world/area_templates.hpp`
- `native/include/dao/world/area_scene.hpp`
- `native/include/dao/world/area_collision.hpp`
- `native/include/dao/world/model_collision.hpp`
- `native/include/dao/world/navigation.hpp`
- `native/include/dao/world/room_layout.hpp`
- `native/src/content/campaign.cpp`
- `native/src/content/catalog.cpp`
- `native/src/content/container.cpp`
- `native/src/content/resource_index.cpp`
- `native/src/content/resource_manager.cpp`
- `native/src/content/talk_table.cpp`
- `native/src/content/talk_table_set.cpp`
- `native/src/gff3/gff3.cpp`
- `native/src/gff4/gff4.cpp`
- `native/src/physics/pose.cpp`
- `native/src/runtime/runtime.cpp`
- `native/src/physics/phy_scene.cpp`
- `native/src/physics/opf_scene.cpp`
- `native/src/world/area_layout.cpp`
- `native/src/world/area_objects.cpp`
- `native/src/world/area_templates.cpp`
- `native/src/world/area_scene.cpp`
- `native/src/world/area_collision.cpp`
- `native/src/world/model_collision.cpp`
- `native/src/world/navigation.cpp`
- `native/src/world/room_layout.cpp`
- `native/src/xml/xml.cpp`
- `native/tools/dao-container-scan.cpp`
- `native/tools/dao-gff3-dump.cpp`
- `native/tools/dao-area-scan.cpp`
- `native/tools/dao-gff4-scan.cpp`
- `native/tools/dao-gff4-values.cpp`
- `native/tools/dao-phy-scan.cpp`
- `native/tools/dao-opf-scan.cpp`
- `native/tools/dao-rml-scan.cpp`
- `native/tools/dao-content-catalog.cpp`
- `native/tools/dao-resource-index.cpp`
- `native/tools/dao-area-layout-scan.cpp`
- `native/tools/dao-area-collision-scan.cpp`
- `native/tools/dao-resource-manager.cpp`
- `native/tools/dao-area-scene.cpp`
- `native/tools/dao-area-objects.cpp`
- `native/tools/dao-area-templates.cpp`
- `native/tools/dao-campaign.cpp`
- `native/tools/dao-runtime.cpp`
- `native/tools/dao-talk-table.cpp`
- `native/tools/compare_gff3_hash.py`
- `native/tools/compare_gff4_structure.py`
- `native/tools/compare_gff4_values.py`
- `native/tools/compare_phy_scan.py`
- `native/tools/compare_opf_scan.py`
- `native/tools/compare_rml_scan.py`
- `native/tools/compare_content_catalog.py`
- `native/tools/compare_resource_index.py`
- `native/tools/compare_area_layout_scan.py`
- `native/tools/compare_area_collision_scan.py`
- `native/tools/compare_resource_manager.py`
- `native/tools/compare_area_scene.py`
- `native/tools/compare_area_objects.py`
- `native/tools/compare_area_templates.py`
- `native/tools/compare_campaign.py`
- `native/tools/compare_runtime.py`
- `native/tools/compare_talk_table.py`
- `native/tests/container_tests.cpp`
- `native/tests/gff3_tests.cpp`
- `native/tests/gff4_tests.cpp`
- `native/tests/gff4_values_tests.cpp`
- `native/tests/physics_tests.cpp`
- `native/tests/room_layout_tests.cpp`
- `native/tests/content_index_tests.cpp`
- `native/tests/area_layout_tests.cpp`
- `native/tests/collision_tests.cpp`
- `native/tests/area_scene_tests.cpp`
- `native/tests/area_objects_tests.cpp`
- `native/tests/area_templates_tests.cpp`
- `native/tests/campaign_tests.cpp`
- `native/tests/runtime_tests.cpp`
- `native/tests/talk_table_tests.cpp`
- `native/tests/talk_table_set_tests.cpp`
- `docs/native/phase-1-container-core.md`
- `docs/native/phase-2-gff3-core.md`
- `docs/native/phase-3-gff4-structure.md`
- `docs/native/phase-4-gff4-values.md`
- `docs/native/phase-5-physics.md`
- `docs/native/phase-6-room-layout.md`
- `docs/native/phase-7-resource-index.md`
- `docs/native/phase-8-area-layout-navigation.md`
- `docs/native/phase-9-model-area-collision.md`
- `docs/native/phase-10-area-scene-resource-manager.md`
- `docs/native/phase-11-area-objects.md`
- `docs/native/phase-12-campaign.md`
- `docs/native/phase-13-runtime-shell.md`
- `docs/native/phase-14-talk-table.md`
- `docs/native/phase-15-area-templates.md`
- `docs/native/phase-16-talk-table-set.md`
- `docs/native/phase-17-template-references.md`
- `src/dao_port/gff4.py`
- `src/dao_port/gff3.py`
- `src/dao_port/area_objects.py`
- `src/dao_port/area_templates.py`
- `src/dao_port/module_config.py`
- `src/dao_port/area_resources.py`
- `src/dao_port/area_layout.py`
- `src/dao_port/room_layout.py`
- `src/dao_port/navigation.py`
- `src/dao_port/physics_scene.py`
- `src/dao_port/collision_scene.py`
- `src/dao_port/phy_scene.py`
- `src/dao_port/model_collision.py`
- `src/dao_port/area_collision.py`
- `src/dao_port/area_scene.py`
- `src/dao_port/resource_manager.py`
- `src/dao_port/runtime.py`
- `src/dao_port/talk_table.py`
- `src/dao_port/talk_table_set.py`
- `src/dao_port/index_cache.py`
- `tests/test_content_catalog.py`
- `tests/test_resource_inventory.py`
- `tests/test_resource_container.py`
- `tests/test_resource_index.py`
- `tests/test_gff4.py`
- `tests/test_module_config.py`
- `tests/test_area_resources.py`
- `tests/test_area_layout.py`
- `tests/test_room_layout.py`
- `tests/test_navigation.py`
- `tests/test_physics_scene.py`
- `tests/test_collision_scene.py`
- `tests/test_phy_scene.py`
- `tests/test_model_collision.py`
- `tests/test_area_collision.py`
- `tests/test_area_scene.py`
- `tests/test_resource_manager.py`
- `tests/test_runtime.py`
- `tests/test_index_cache.py`
- `tests/test_gff3.py`
- `tests/test_area_objects.py`
- `tests/test_area_templates.py`
- `tests/test_talk_table.py`
- `tests/test_talk_table_set.py`
- `docs/reverse-engineering/phase-1.md`
- `docs/reverse-engineering/phase-2-launch-and-dlc.md`
- `docs/reverse-engineering/phase-3-content-manager.md`
- `docs/reverse-engineering/phase-4-resource-containers.md`
- `docs/reverse-engineering/phase-5-resource-index.md`
- `docs/reverse-engineering/phase-6-gff-module-config.md`
- `docs/reverse-engineering/phase-7-area-resources.md`
- `docs/reverse-engineering/phase-8-executable-protection.md`
- `docs/reverse-engineering/phase-9-xbox360-recomp.md`
- `PROJECT_STATE.md`

## Important Context

- Cabeça do jogador: `chargenmorphcfg.xml` (`packages/core/data/misc.erf`)
  lista 84 `.mop` em `packages/core/data/chargen.rim` (GFF4 `MOP ` V1.0,
  `23008` nome, `23000` malhas, `23001` texturas `t1_skn_*`/`t3_*`, `23014`/
  `23015`/`23018` sliders, `23022` três strings). Todos referenciam
  `<raça><sexo>_uhm_basa_0`, `_uem_basa_0`, `_ulm_basa_0`; só o cabelo varia.
  `apr_base` `10050` = `*_hed_dcp_*` é decapitação, não cabeça viva.
- Ordem de containers: precedência de camada → `Priority` → **maior número de
  patch** → caminho. 792 nomes aparecem em mais de um patch `.erf`; 169 de 201
  amostrados têm conteúdo diferente entre o mais antigo e o mais novo.
- `_ll`/`_lowlod` **não** são LOD: 0 pares `X`/`X_ll` nas duas direções.

- Jogo analisado: `DAOrigins.exe`, SHA-256
  `400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd`.
- Instalação local: `/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition`.
- O entry point virtual observado é `0x00DED2EE`; o valor PE RVA é
  `0x009ED2EE`.
- O catálogo real contém 19 AddIns, 9 Offers e 19 itens com `Enabled=1`.
- A instalação contém 10.506 containers ERF/RIM reconhecidos como ERF V2.x:
  10.142 V2.0, 346 V2.2 e 18 V2.1 ASCII.
- Não presumir que strings sem xrefs diretas estejam mortas; o jogo usa
  parsers, tabelas e referências indiretas.
- Build nativo: `cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release`,
  `cmake --build native/build`, `ctest --test-dir native/build --output-on-failure`.
- `.are`/`.utp`/`.utc` são **GFF V3.2** (`ARE ` + `V3.2`), com labels por
  nome e strings prefixadas por comprimento; `.rml` é GFF V4.0 com labels
  numéricos.
- O `.are` de cada área fica no RIM de layout do módulo
  (`modules/<módulo>/data/al_*.rim`), não no RIM do ambiente.
- `DAOrigins.exe` da Steam tem `.text` cifrado (entropia 7,997 por bloco de
  64 KB), entry point em `.bind` e imports intactos: invólucro CEG. Nenhuma
  conclusão de código deve ser tirada de buscas no `.text` em disco.
- Regra inviolável: a instalação em `/mnt/Vinganca_Rainha_Ana/.../Dragon Age
  Ultimate Edition` é somente leitura. Nenhuma ferramenta pode criar,
  modificar, apagar, renomear ou substituir arquivos nela.
- O índice atual é heurístico e não deve ser confundido com a ordem definitiva
  do engine original.
- A instalação não possui diretório `override`; patches reais estão em
  `modules/single player/patch`, `packages/core/patch` e
  `packages/core_ep1/patch`.
- Colisões não são apenas idioma: 44.184 dos 48.337 nomes colidem sem qualquer
  variação de idioma, então o override entre containers é obrigatório.
- O `CIF` não é XML: é GFF V4.0 tipo `CIF V0.1`. Strings incluem o terminador
  NUL no comprimento; o modelo remove o NUL, o leitor GFF4 preserva o dado.
- Os resrefs do `CIF` têm no máximo 16 caracteres e podem diferir em caixa do
  nome real no disco; toda resolução de conteúdo deve ser case-insensitive por
  componente.
- `al_char_stage`, referenciado pela área de debug `char_stage`, não existe no
  disco. Conteúdo de debug pode faltar e não indica instalação corrompida.
- O RIM principal do ambiente concentra os `.rml` de todas as salas e alguns
  modelos compartilhados; os RIMs `_x_y_z.rim` contêm os modelos exclusivos de
  uma sala. Um `.rml` sem RIM de sala pode estar correto.
- `gpu.rim` é textura (DDS), não geometria. `.arl` é layout, salas e navegação;
  `.opf` é colisão estática PhysX. Os três têm papéis distintos.
- Listas do `NAVI` podem passar de 1,6 milhão de elementos; nunca decodificar
  o `ARL` inteiro com `read_gff4`. Usar `read_gff4_selected` com `skip`.
- Talk tables são GFF V4.0 `TLK V0.2`: um único campo `19001` com lista de
  structs `STRN` (`19002` id `uint32`, `19003` texto `string`). A instalação
  tem 811 `.tlk`, 557.037 entradas e 139.131 sentinelas `0xFFFFFFFF` vazios; a
  única duplicata é esse sentinela. O maior arquivo tem 194.753 entradas, então
  os leitores GFF4 aceitam `max_elements` explícito (talk table usa 10.000.000)
  sem afrouxar o limite default de 100.000 dos demais formatos.
- O texto da talk table é preservado como armazenado (NULs embutidos/finais) e
  o digest usa UTF-8, porque há texto russo e polonês; não usar Latin-1.
- As talk tables são selecionadas por pacote da campanha, diretório do módulo
  e Addins habilitados, com sufixo de idioma exato. O diretório `core` de um
  Addin usa `<addin>_c_<idioma>.tlk`; módulo/pacote usam `<nome>_<idioma>.tlk`.
  A variante `_f` é esparsa, não existe em inglês e fica separada da base; não
  há fallback de idioma nem escolha automática de `_f`.
- Offers não têm bit `Enabled` observado no catálogo; suas tabelas só entram
  com `--offer` explícito. No conjunto base inglês da campanha (40 tabelas,
  237.587 ids) não há conflito de texto; ids repetidos divergentes viram
  `conflict`, sem vencedor assumido.
- Dos 5.532 `LocName.string_ref` numéricos dos templates legíveis, 5.521
  resolvem no conjunto padrão. Dez pertencem a Offers e um (`458760`,
  `str200ip_sec_spl_fire.utp`) não existe em nenhum `.tlk` inglês.
- `Conversation` (UTP) e `DialogResRef` (UTC) apontam para `.dlg`; `EventScript`
  aponta para `.ncs`. A associação é empírica: 1.497/1.520 usos de diálogo,
  129/129 de `Conversation` e 916/918 resrefs de script casam no índice; não há
  `.nss`-only, então não se tenta fallback. Os alvos não são lidos nem
  executados, e ausências (`ss_ghoul_*`, `openthedoor`) permanecem `not_found`.
- Payloads de RIM/ERF são lidos somente em memória por
  `resource_container.read_entry`, com limite de tamanho; nada é extraído para
  o disco nem descriptografado.
- Referências `_ll` em `.rml` são variantes de low LOD sem recurso próprio na
  instalação. Não tratá-las como conteúdo base ausente sem evidência do
  binário.
- `AreaGridData`, `AreaGridHeight`, `AreaGridRoomID` e `AreaGridLink` têm uma
  entrada por célula; `AreaGridLinkID` está vazia em toda a instalação.
  `den510c` não tem pathfind export e precisa ser aceito sem navegação.
- O `.opf` tem dois `uint32` no início (tamanho total e tamanho do XML),
  depois o documento `NxuStream2` e um bloco binário "cooked" após
  `</NXUSTREAM2>`. Não interpretar os bytes após o fechamento como XML.
- `AreaGridHeight / 16` é o Z em unidades de mundo. A escala foi confirmada
  comparando os limites de Z do `.opf` com `min/max(AreaGridHeight)/16` nos 116
  ambientes com geometria de triângulos.
- `AreaGridData` só assume 1, 9 e 10 em toda a instalação. Em `lak100d`, 10 é
  piso plano, 9 aparece em faixas inclinadas (paredes/encostas/escadas) e 1 em
  manchas planas. A semântica exata ainda não foi confirmada no binário.
- A colisão do `.opf` é apenas a estática do ambiente. Os modelos têm `.phy`
  dentro dos RIMs de sala; o leitor já existe, mas falta integrá-lo ao
  carregador de áreas.
- `.phy` é autocontido: a `shape.position` já inclui a compensação de bake.
  Compor `.phy` + `.rml` equivale a `globalPose ∘ localPose` do `.opf`; não
  somar as duas transformações de novo.
- Nem todo `.phy` tem geometria: 4.532 dos 10.838 têm shapes. Modelos sem
  colisão são um caso válido e não indicam leitura falha.
- `.phy` `6240` não é escala geométrica; `6076` é escala de build do PhysX.
  Nenhum dos dois deve ser aplicado aos vértices.
- GFF4 de PC usa plataforma `PC  `, little-endian e strings UTF-16LE; o
  engine procura campos por label e usa default quando o campo falta. O limite
  de profundidade é 64, com máximo real medido de 37 nas hierarquias de modelo.
- ERF/RIM de PC V2.0/V2.2 têm assinatura UTF-16LE e tabelas de 72/76 bytes;
  V2.1 ASCII de 44 bytes também aparece nos RIMs de ambiente de Addins. Os 346
  containers V2.2 têm flags `0x21` (criptografia `2`) e são conteúdo de DLC
  ilegível sem a chave.
- Fatos do recompilado de Xbox 360 estão em
  `docs/reverse-engineering/phase-9-xbox360-recomp.md`; nenhum código do
  repositório foi copiado. Endereços, XEX/STFS/XMA, tiling Xenos e o renderer
  do Xenia não se aplicam ao port de PC.
- Os modelos compartilhados (props, escadas, vegetação) não estão no diretório
  do ambiente: ficam em `packages/core/data/modelhierarchies.erf`. A resolução
  da colisão de área consulta primeiro os RIMs do ambiente e depois o índice
  global.
- `area_collision` é somente leitura e não grava o `TriangleSoup`; a conversão
  da área inteira de `lak100d` leva ~33 s, quase todo o tempo no índice global.
