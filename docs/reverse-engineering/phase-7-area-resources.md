# Fase 7 — Recursos de área e ambiente

## Objetivo

Depois de mapear a árvore de áreas do `CIF`, esta fase liga cada área aos
arquivos que o motor realmente carrega: o RIM de layout do módulo, o RIM
principal do ambiente, as variantes por sala, os `gpu.rim`, o `.arl` e o
`.opf`. Tudo foi lido de forma limitada e somente leitura.

## Resumo agregado das 238 áreas

O comando `dao-area-resources` percorre todas as áreas do `CIF`, resolve os
caminhos com comparação case-insensitive e lê apenas as tabelas de entrada dos
containers:

```text
áreas                                238
ambientes únicos                     152
layouts únicos                       191
recursos únicos (ambiente+layout)  23.758
entradas de ambiente               16.513
entradas de layout                 17.758
ambientes ausentes                      0
layouts ausentes                        1  (al_char_stage, debug)
diretórios de ambiente                152
RIMs de sala                         1.991
variantes gpu.rim                    2.338
gpu.rim sem RIM de sala               212
```

Sufixos mais comuns:

```text
ambiente   rml 6.001  mmh 2.592  phy 2.587  mao 2.061  msh 2.061
           spt   552  gda   341  gff   144  wnd   91  mtx 62
layout     ncs 4.825  utc 4.196  utp 2.787  dlg 2.185  stg 1.256
           utt 1.248  cut   549  are   334  uti  312  utm 62
```

O tempo de execução local foi inferior a um segundo, porque apenas cabeçalhos
e tabelas de 72 bytes por entrada são lidos.

### Área, ambiente e layout

Uma área do `CIF` aponta para um ambiente e para um RIM de layout. A relação
não é um-para-um: `lak100d` é usado por quatro áreas.

```text
arl100ar_redcliffe_village    lak100d  al_arl01al_redcliffe_villag
zz_redcliffe_day_cutscene     lak100d  al_arl01al_redcliffe_villag
cli100ar_redcliffe_village    lak100d  al_cli100ar_redcliffe_villa
epi200ar_players_funeral      lak100d  al_epi200ar_players_funeral
```

O RIM de layout não tem `.rml`: ele guarda conteúdo de jogo (`.are`, `.utc`,
`.utp`, `.ncs`, `.dlg`, `.stg`, `.utt`). As 95 salas de `lak100d` e todas as
instâncias de modelo vêm do RIM do ambiente. Por isso o runtime resolve
`área -> ambiente` para geometria, salas e colisão; os atores específicos de
cada área virão do `.are` do layout, que ainda não é lido.

## `ARL` — metadados do ambiente

Cada ambiente tem um `<ambiente>.arl` em `packages/core/env/`, por exemplo
`lak100d.arl` (7.039.372 bytes). O cabeçalho é:

```text
GFF V4.0
PC
ARL V4.0
13 templates
```

Os 13 templates são `AREA`, `SPT `, `WIND`, `ATMO`, `CLDS`, `ROOM`, `FBEP`,
`FBE `, `SECT`, `SPHY`, `NAVI`, `ARPA` e `LSUB`. Campos relevantes do template
`AREA`:

| Label | Nome | Uso |
| --- | --- | --- |
| 3011 | `EnvAreaID` | identificador da área |
| 3012 | `EnvAreaName` | nome legível (`RedCliffe`) |
| 3016 | `EnvAreaRoomList` | lista de `ROOM` |
| 3020 | `EnvAreaPathfindExport` | `ARPA`, que contém a grade `NAVI` |
| 3024 | `EnvAreaCenter` | centro da área |
| 3025 | `EnvAreaSkydomeModel` | modelo de céu |
| 3027 | `EnvAreaGlobalwindResRef` | recurso de vento global |
| 3122–3126 | `EnvAreaChunk*` | grade de chunks (linhas, colunas, tamanho) |
| 3127 | `EnvAreaLayoutName` | nome do layout (`Lak100d`) |
| 3128 | `EnvAreaStartPointName` | ponto inicial |
| 3129 / 3134 | `EnvAreaCutoff*` | altura e ativação do corte |
| 3138–3139 | `EnvMinimap*` | limites do minimapa |
| 3148–3152 | `EnvAreaSunlight*` | luz solar |
| 3802 | `LvlLightSubsetTotalEntries` | entradas de luz |

Cada `ROOM` contém:

| Label | Nome | Uso |
| --- | --- | --- |
| 3031 | `EnvRoomID` | identificador da sala |
| 3033 | `EnvRoomFile` | resref da sala (`lak100d_2_3`) |
| 3140 | `EnvRoomLowerLeftPoint` | canto inferior esquerdo |
| 3141 | `EnvRoomUpperRightPoint` | canto superior direito |

O `AREA` aponta para `ARPA`, e `ARPA` aponta para `NAVI`. A grade `NAVI` guarda
listas que crescem com a área:

| Label | Nome | Tamanho observado |
| --- | --- | --- |
| 3086 | `AreaGridNbColumns` | 1.012 colunas em `lak100d` |
| 3087 | `AreaGridNbRows` | 1.062 linhas em `lak100d` |
| 3088 | `AreaGridCellSize` | 0,5 |
| 3092 | `AreaGridData` | uma entrada por célula |
| 3093 | `AreaGridHeight` | uma altura por célula |
| 3095 | `AreaGridAbstractSectors` | setores abstratos |
| 3114 | `AreaGridRoomID` | sala por célula |
| 3117 / 3118 | `AreaGridLink*` | conexões entre salas |
| 3744 / 3745 | `EnvStatPhys*` | física estática por célula |

Em `lak100d`, a grade 1.012 × 1.062 tem 1.074.744 células e uma das listas
chega a 1.633.930 elementos. O leitor `read_gff4_selected` aceita um conjunto
de labels a ignorar em qualquer profundidade, então a metadata é lida sem
decodificar essas listas.

### Leitura da grade `NAVI`

`src/dao_port/navigation.py` localiza os blocos crus das listas com
`gff4.locate_list` e os lê em massa com `array.array`, sem criar um objeto
Python por célula. Para `lak100d`, as listas `AreaGridData`, `AreaGridHeight`
e `AreaGridRoomID` têm exatamente 1.074.744 elementos, um por célula.

Foram lidos os 158 `.arl`:

```text
com grade NAVI              157
sem pathfind export           1  (den510c)
total de células     28.423.059
maior grade      1.654.782 células (ost000c)
listas com contagem != células  0
```

As listas observadas têm estes intervalos:

```text
AreaGridData      uint8    1..10
AreaGridHeight    sint16   -1.188..2.881
AreaGridRoomID    sint8    -1..70
AreaGridLink      uint8    0..1
AreaGridLinkID    uint16   vazia em todos os ARLs
```

O campo `AreaGridLinkID` não apareceu preenchido em nenhum ambiente. O
significado exato de `AreaGridData` e `AreaGridLink` ainda precisa de
confirmação no binário.

### Escala de altura e flags da grade

`AreaGridHeight / 16` corresponde ao Z em unidades de mundo. A comparação com
os limites do `.opf` confirma a escala: nos 116 ambientes com geometria de
triângulos, os limites de Z do `.opf` ficam dentro de poucos metros de
`min(AreaGridHeight)/16` e `max(AreaGridHeight)/16`. Em 48 ambientes a
diferença é menor que 1 m nos dois extremos; a diferença média é de +0,5 m no
mínimo e −2,0 m no máximo. As maiores diferenças aparecem em ambientes onde
parte da colisão está nos `.phy` dos modelos, não no `.opf` estático.

`AreaGridData` assume somente os valores 1, 9 e 10 em toda a instalação:

```text
valor   células (global)   observação em lak100d
1            3.749.582     manchas planas (gradiente mediano 0,06 m/célula)
9            2.676.532     faixas estreitas e inclinadas (p50 0,25, p90 1,38)
10          21.996.945     piso plano dominante (gradiente mediano 0,00)
```

Os valores 9 e 1 aparecem em faixas de parede, encosta e escada, mas a
semântica exata (flags de piso/parede ou tipo de superfície) ainda não foi
confirmada no binário.

### Cobertura real

Foram lidos os 158 `.arl` da instalação:

```text
ARLs                         158
salas                      3.431
com grade NAVI               157
maior grade      1.654.782 células (ost000c, 1.158 × 1.429)
```

## `RML` — layout de sala

O RIM principal do ambiente contém arquivos `.rml`, um por sala e por chunk.
Um `.rml` é GFF V4.0 tipo `RML V4.0` com 6 templates:

```text
ROOM  UPAR  LMAT  MDL   SCAT  SPT
```

O template `MDL ` descreve cada instância de modelo:

| Label | Nome | Uso |
| --- | --- | --- |
| 4 / 5 | `Position` / `Orientation` | transformação |
| 3059 | `EnvModelScale` | escala |
| 3061 | `EnvModelID` | identificador |
| 3062 | `EnvModelName` | nome da instância |
| 3063 | `EnvModelFile` | resref do modelo |
| 3321 / 3322 | `EnvModelBounds*` | bounds |
| 3326 | `EnvModelLightmapAtlasList` | atlas de lightmap |
| 3506 | `EnvModelUserParamList` | parâmetros |

Exemplo de `lak100d_2_3_0.rml`:

```text
FHEc_BGCliffA_0
FHEc_BGCliffC_0
prp_stage
prp_watchtower_01_0
```

Nenhum desses modelos é exclusivo da sala, então não existe
`lak100d_2_3_0.rim`. Já `lak100d_0_1_0.rml` referencia `lak100d_13_0`, que é
exatamente o modelo fornecido por `lak100d_0_1_0.rim`. A ausência de um RIM de
sala não significa conteúdo faltando: o `.rml` pode apontar para modelos
compartilhados no RIM principal ou em outros pacotes.

Das 3.431 salas, 608 não têm RIM de sala no diretório do ambiente. A análise
dos `.rml` correspondentes separa três casos:

```text
608 salas sem RIM próprio
  222  RML existe, mas não instancia modelos
  299  todos os modelos resolvem no índice global
   87  referenciam apenas modelos `_ll` (low LOD) sem recurso próprio
```

Os 87 casos restantes estão concentrados em `hrt201d` (38), `hrt201n` (18) e
outros ambientes de DLC. Nenhum modelo base (`<sala>.msh`) está ausente nesses
casos; o `.rml` aponta para uma variante `_ll` que o motor pode tratar como
opcional. Não há evidência de conteúdo base faltando.

### Cobertura dos modelos

Foram lidos os `.rml` dos 158 RIMs principais:

```text
RMLs                         6.027
referências de modelo      129.499
modelos únicos               8.906
referências vazias           9.600
modelos sem recurso            113 únicos / 201 referências
ambientes afetados              29
```

As 113 referências sem recurso são majoritariamente sufixos `_ll` e props de
ambientes de DLC (`prp_cai*`, `fci_castcorr_door01`). Elas precisam ser
confirmadas como opcionais ou conteúdo não instalado antes de o renderer
decidir como tratá-las.

## RIMs de sala

Cada `<ambiente>_<x>_<y>_<z>.rim` contém normalmente quatro recursos:

```text
<modelo>.mao   material
<modelo>.mmh   mesh hierarchy
<modelo>.msh   mesh
<modelo>.phy   física
```

Exemplo: `lak100d_0_1_0.rim` contém `lak100d_13_0.{mao,mmh,msh,phy}`. A sala
é carregada por demanda; o `gpu.rim` correspondente fornece apenas texturas.

## `gpu.rim`

Os arquivos `*.gpu.rim` são containers comuns ERF V2.0 cujas entradas são
texturas DDS:

```text
lak100d_0_1_0.gpu.rim   4 DDS   ~1,1 MB
  lak100d_0_1_000.dds   1.048.704 bytes
  lak100d_13_0_a.dds       32.896 bytes
  lak100d_13_0_a2.dds      32.896 bytes
  lak100d_13_0_v.dds       32.896 bytes

lak100d.gpu.rim        80 DDS  ~30,9 MB
  lak100d_0_1_100.dds     262.272 bytes
  lak100d_10_lowlod.dds   174.904 bytes
  ...
```

Não há geometria nos `gpu.rim`: são lightmaps, variações `_a`/`_a2`/`_v` e
LODs. Por isso existem mais `gpu.rim` do que RIMs de sala: uma sala pode ter
textura mesmo quando todos os seus modelos são compartilhados.

## `ARE` — objetos da área

O RIM de layout do módulo guarda um `.are` por área. Ele é **GFF V3.2**, não
V4.0: o cabeçalho começa com `ARE ` + `V3.2` e a tabela de labels guarda nomes
(`Tag`, `CreatureList`, `PlaceableList`, ...), ao contrário dos labels
numéricos de `ARL`/`RML`/`PHY`.

As strings do GFF3 usam prefixo de comprimento e não têm NUL:

```text
CEXOSTRING    (tipo 10)  u32 bytes + texto
RESREF        (tipo 11)  u8  bytes + texto
CEXOLOCSTRING (tipo 12)  total_size u32, string_ref u32, count u32,
                         depois (language u32, length u32, bytes)
```

Muitas locstrings só têm `string_ref` (índice no talk table) e nenhum texto
inline. O leitor preserva o índice, mas ainda não o resolve.

O `.are` de `arl100ar_redcliffe_village` contém 54 criaturas, 156 placeables,
34 triggers, 42 waypoints, 30 sons e 30 stages, além de `Layout=lak100d`,
`MusicPreset=music\ARL_Eamon_village_day`, `NoTeleport=1` e 46 variáveis de
área. Cada objeto traz posição, orientação em quaternion, `TemplateResRef`,
`Tag` e campos específicos (`RoomID1` em placeables, `Sound` em sons,
`Group` em waypoints).

Leitura de todos os `.are` sob `modules/` (605 arquivos em 194 containers):

```text
áreas                     605
layouts distintos         151
criaturas              17.869
placeables             16.004
triggers                9.910
waypoints              12.988
sons                   11.912
stages                  3.023
total de objetos       71.706
erros                       0
tempo                   12,5 s
```

O `.are` fica no RIM de layout (`modules/<módulo>/data/al_*.rim`), não no RIM
do ambiente. Como várias áreas compartilham o mesmo ambiente (`lak100d` serve
quatro), são os objetos do `.are` que distinguem uma área da outra.

### Amostra de carregamento pelo runtime

Doze áreas espalhadas pelo `singleplayer.cif`, sem colisão, todas com `NAVI` e
objetos:

```text
área                                ambiente  salas  instâncias  objetos
arl100ar_redcliffe_village          lak100d      95        1.684      346
bdc130ar_tapsters_tavern            orz101d       1          156       52
bhm100ar_tower_level_1              lak303d       9        1.201      145
cir300ar_fade                       oth001d     295          559      118
cli220ar_fort_roof_1                den502d       7          834      174
den310ar_cityelf_pc_house           den201d       1          125       11
den950ar_alley_justice_1            den900d      17          777       38
lot100ar_lothering                  hrt000d     293        1.975      444
orz310ar_shaperate                  orz304d       1          565       40
pre410ar_tower_level_1              ost001d       9          569       99
ran240ar_forest_ds_2                brc501d      61          102       55
ran920ar_sp_supermetal              lgt605d      19          437       21
```

Três áreas com colisão:

```text
bhm100ar_tower_level_1   lak303d    9 salas    1.882 triângulos   7,5 s
ran240ar_forest_ds_2     brc501d   61 salas   55.932 triângulos   0,5 s
lot100ar_lothering       hrt000d  293 salas  119.028 triângulos  11,1 s
```

`brc501d` e `hrt000d` não têm `.opf`; a colisão vem só dos `.phy` dos modelos.
O runtime registra o aviso e continua, em vez de falhar a área.

## `.opf` — física estática

O `.opf` começa com dois `uint32` (tamanho total e tamanho do XML) seguidos de
um documento PhysX `NxuStream2` e de um bloco binário "cooked" no final:

```text
<NXUSTREAM2>
  <NxuPhysicsCollection id="Static Physics" sdkVersion="272" nxuVersion="103">
    <NxPhysicsSDKDesc ...>
    <NxTriangleMeshDesc id="TriangleMesh_0" ...>
      <NxSimpleTriangleMesh>
        <points>...</points>
        <triangles>...</triangles>
      </NxSimpleTriangleMesh>
    </NxTriangleMeshDesc>
    <NxActorDesc id="Actor_0" name="prp_rowboat01_0.GOB" hasBody="false">
      <globalPose>...</globalPose>
      <NxTriangleMeshShapeDesc meshData="TriangleMesh_1">
        <NxShapeDesc>...</NxShapeDesc>
      </NxTriangleMeshShapeDesc>
      <NxCapsuleShapeDesc ...>
      <NxBoxShapeDesc ...>
    </NxActorDesc>
  </NxuPhysicsCollection>
</NXUSTREAM2>
```

O XML termina em `</NXUSTREAM2>`; os bytes seguintes são dados cozidos do
PhysX e não fazem parte do documento XML. `src/dao_port/physics_scene.py` lê
somente o XML e as estatísticas dos meshes, sem converter a geometria.

Em `lak100d.opf`:

```text
malhas de triângulo        32
vértices               41.455
triângulos             67.333
atores                    748
shapes                  1.000   (32 triângulo, 170 cápsula, 798 caixa)
atores com corpo            0
```

Cobertura dos 132 `.opf` da instalação:

```text
arquivos                  132
erros                       0
malhas                  9.176
vértices            1.464.248
triângulos          2.506.410
atores                 65.896
shapes                 98.996
  caixa                62.784
  cápsula              24.751
  malha                 9.176
  esfera                2.285
atores com corpo            0
```

Todos os atores são estáticos (`hasBody=false`). O maior arquivo é
`lak405d.opf` (12.202.605 bytes) com 566 malhas, 1.760 atores e 2.627 shapes.
A leitura dos 132 arquivos leva cerca de 7 s.

### Colisão em espaço de mundo

`src/dao_port/collision_scene.py` lê o XML, converte os pontos das malhas para
`array('f')`, compõe as poses `globalPose × localPose` e produz um
`TriangleSoup` com vértices, triângulos e o grupo de cada triângulo em espaço
de mundo. Caixas, cápsulas e esferas permanecem como primitivas com pose de
mundo.

Cobertura dos 132 `.opf`:

```text
malhas instanciadas            9.176
triângulos instanciados    2.506.410
referências de malha ausentes      0
grupos                    0: 978   5: 98.018
```

Cada malha é instanciada exatamente uma vez. Em `lak100d`, a caixa de colisão
é x 23,22..528,14, y −0,95..528,66, z −12,47..103,38. A grade `NAVI` do mesmo
ambiente começa em (22,72, −1,45) com 1.012 × 1.062 células de 0,5, ou seja,
x 22,72..528,72 e y −1,45..529,55. Os limites de colisão ficam contidos na
extensão da grade com margem de 1 unidade em 116 dos 132 ambientes; os outros
16 têm apenas primitivas e nenhuma malha de triângulo.

## `.phy` — colisão dos modelos

Cada modelo referenciado por um `.rml` tem um `.phy` no mesmo RIM de sala (ou no
RIM principal do ambiente, para modelos compartilhados). O payload é GFF V4.0
tipo `PHY V0.1`. A árvore genérica contém shapes (`shap`) de quatro tipos:

```text
6058  tipo            1 esfera, 2 caixa, 3 cápsula, 5 malha
6059  nome
6060  quaternion      (x, y, z, w)
6061  posição
6071  dimensões da caixa
6072  raio da cápsula
6073  altura da cápsula
6076  escala de build do PhysX (0,001), não aplicada aos vértices
6077  blob `NXS` (somente malhas)
6240  parâmetro escalar por shape (ver abaixo)
6241  nome alternativo
```

O blob de malha começa em `NXS\x01` seguido de `MESH`. A versão fica em +8, as
flags em +12 (8, 10 e 18 na instalação), a escala em +16, o número de vértices
em +28, o número de triângulos em +32, os vértices em +36 (12 bytes cada) e os
índices em seguida. A largura do índice é `u8` com até 0x100 vértices, `u16`
até 0x10000 e `u32` acima disso. Depois dos índices há chunks `OPC\x01` e
`HBM\x01` que não são interpretados. `src/dao_port/phy_scene.py` lê o payload
em memória e mantém as coordenadas locais do modelo.

Cobertura dos 10.838 `.phy`:

```text
arquivos                 10.838
com geometria             4.532
blobs `NXS`/`MESH`        6.774
bytes de blob       169.788.434
shapes                    7.839
  malha                   6.774
  cápsula                   958
  caixa                     106
  esfera                      1
triângulos            8.510.158
vértices              4.942.697
```

O campo `6240` **não é escala geométrica**: é 0,0 em todas as 6.774 shapes de
malha e fica entre 0,0017 e 0,02 em caixas, cápsulas e esferas. Ele é
preservado como metadado (`SHAPE_PARAMETER`) e nunca é aplicado aos vértices.
O campo `6076` também não é aplicado: é a escala de build do PhysX.

### Colocação em espaço de mundo

`src/dao_port/model_collision.py` compõe a pose da sala, a pose do modelo e a
pose da shape:

```text
world = T(room.position) . R(room.orientation)
      . T(model.position) . R(model.orientation) . S(model.scale)
      . T(shape.position) . R(shape.orientation)
```

Quaternions são `(x, y, z, w)`. A escala do modelo é aplicada por hipótese;
todos os 584 atores-modelo comparados têm escala 1,0, então a instalação não
permite validar escala diferente de 1.

A composição foi validada contra o `.opf` estático do próprio jogo:

```text
atores-modelo comparados                 584
erro de translação/rotação               0,0
malhas comparadas                        954
vértices idênticos                       954
erro máximo de vértice              3,05e-05
pontos brutos `.phy` = `.opf`      byte a byte
```

Ou seja, o `.phy` é autocontido: a `shape.position` já inclui a compensação de
bake, e compor `.phy` + `.rml` equivale a `globalPose ∘ localPose` do `.opf`.
Em `lak100d_2_2_1.rml`, o modelo `lak100d_18_1` é colocado em
(197,90, 197,89, 0,00) com 3.715 vértices e 6.518 triângulos, dentro da
extensão da grade `NAVI`.

### Colisão da área completa

`src/dao_port/area_collision.py` junta as duas fontes de colisão de um
ambiente: a estática do `.opf` e os `.phy` de todos os modelos instanciados
pelos `.rml` do RIM principal. O resultado é um único `TriangleSoup` em espaço
de mundo; os triângulos do `.opf` mantêm o grupo original e os dos modelos
recebem `MODEL_GROUP = -2`.

Os modelos compartilhados (props, escadas, vegetação) não ficam no diretório do
ambiente: eles estão em `packages/core/data/modelhierarchies.erf`. Por isso a
resolução tem duas etapas:

1. índice local dos RIMs do ambiente, que tem prioridade e contém as versões
   específicas de sala;
2. índice global de recursos (`resource_index`), usado como fallback para os
   modelos compartilhados.

Na instalação, a precedência local-primeiro não altera nenhum resultado: os
6.195 candidatos `.phy` de `packages/core/env` não compartilham nome com
nenhum `modelhierarchies.erf`. As 1.688 colisões de nome `.phy` ocorrem entre
`modelhierarchies.erf` de módulos/DLCs diferentes (por exemplo
`Addins/dao_prc_cp_2` e `packages/core`), não entre um RIM de ambiente e o
modelhierarchies do core.

Em `lak100d`:

```text
layouts de sala                        95
entradas de modelo                  1.684
  sem arquivo                         383
  instâncias colocadas              1.301
  modelos distintos                   218
triângulos do .opf                 67.333
triângulos dos modelos            130.738
triângulos totais                 198.071
primitivas dos modelos              1.588
instâncias com .phy vazio             147
modelos sem .phy                        0
```

Em `den510c` (área sem `NAVI` e sem `.opf`): 2.009 instâncias, 610 modelos,
159.310 triângulos e 2.183 primitivas, sem erro. Isso confirma que a ausência
de `.opf` ou de pathfind não impede a colisão dos modelos.

Validação sobre todos os 158 ambientes de `packages/core/env`:

```text
ambientes                              158
falhas                                   0
instâncias de modelo               129.292
instâncias com .phy vazio           32.919
triângulos (soma das áreas)      8.701.512
primitivas                         145.082
nomes de modelo sem .phy               124
tempo total (com índice)            847,4 s
```

Os 124 nomes sem `.phy` são quase todos variantes `_ll` de low LOD, além de
casos isolados como `af_tev_wall_24`, `ost000a_water_10325` e
`fci_castcorr_door01`. Nenhuma área falhou.

O `.phy` vazio é comum e válido: 4.532 dos 10.838 arquivos têm geometria. O
leitor agregado não emite um aviso por arquivo vazio; ele conta as instâncias
sem colisão e informa apenas o total. Escalas de modelo diferentes de 1,0
(ex.: `fxe_fire_large_p` com 1,2 e 1,5) continuam sendo aplicadas por hipótese
e geram aviso.

### Carregador de área

`src/dao_port/area_scene.py` é a primeira visão voltada ao runtime: junta a
metadata do `ARL`, a grade `NAVI`, os `.rml` das salas e a colisão da área em
um único objeto `AreaScene`. A colisão e a navegação podem ser omitidas para
inspeção rápida.

```text
lak100d: 95 salas, 1.684 instâncias, 1.012 × 1.062 células,
         198.071 triângulos de colisão, 1.588 primitivas, 0 modelos sem .phy
den510c: 513 salas, 2.116 instâncias, sem NAVI (aceito), sem .opf
```

O carregador aceita nome de ambiente, diretório, `.arl` ou `.opf`. Com
`--root`, resolve o nome em `packages/core/env` e usa o índice global para os
`.phy` compartilhados; sem `--root`, só os RIMs do ambiente são consultados.

## Ferramentas

```bash
PYTHONPATH=src python3 -m dao_port.area_resources \
  "<root>/modules/single player/singleplayer.cif" \
  --root "<root>" --pretty

PYTHONPATH=src python3 -m dao_port.area_resources \
  "<root>/modules/single player/singleplayer.cif" \
  --root "<root>" --area arl100ar_redcliffe_village --pretty

PYTHONPATH=src python3 -m dao_port.area_layout \
  "<root>/packages/core/env/lak100d.arl" --summary --pretty
```

`area_resources` resume todos os containers de uma área; `area_layout` lê a
metadata do `ARL` sem decodificar a grade de navegação. Ambos são somente
leitura e não extraem payloads.

Os `.rml` são lidos diretamente do RIM principal, em memória:

```bash
PYTHONPATH=src python3 -m dao_port.room_layout \
  "<root>/packages/core/env/lak100d/lak100d.rim" --list

PYTHONPATH=src python3 -m dao_port.room_layout \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_3_0.rml --summary --pretty

PYTHONPATH=src python3 -m dao_port.navigation \
  "<root>/packages/core/env/lak100d.arl" --pretty

PYTHONPATH=src python3 -m dao_port.navigation \
  "<root>/packages/core/env/lak100d.arl" --rooms --sample 16 --pretty

PYTHONPATH=src python3 -m dao_port.physics_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.physics_scene \
  "<root>/packages/core/env/lak100d.opf" --meshes --actors --limit 5 --pretty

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
  lak100d --root "<root>" --no-collision --pretty

PYTHONPATH=src python3 -m dao_port.area_scene \
  lak100d --root "<root>" --rooms --pretty

PYTHONPATH=src python3 -m dao_port.area_objects \
  "<root>/modules/single player/data/al_arl01al_redcliffe_villag.rim" \
  --entry arl100ar_redcliffe_village.are --pretty

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --objects --no-collision -v
```

`phy_scene` lê um `.phy` e, com `-v`, registra cada blob decodificado e avisa
quando uma shape de malha não tem blob. `model_collision` procura o `.phy` no
container do `.rml` e nos RIMs irmãos, compõe a pose de mundo e, com `-v`,
registra o container resolvido, a pose da sala/modelo e as contagens.
`area_collision` junta a estática do `.opf` com todos os modelos da área; sem
`--root` ele usa apenas os RIMs do ambiente e deixa os modelos compartilhados
sem resolução.

`resource_container.read_entry` localiza uma entrada pelo nome e devolve
somente os bytes armazenados, sem gravar arquivos nem descriptografar V2.2.

## Limitações

- O significado de `AreaGridData`, `AreaGridLink` e `AreaGridLinkID` ainda não
  foi confirmado no binário; a escala de `AreaGridHeight` (`/16`) foi
  confirmada apenas empiricamente contra o `.opf`.
- `den510c` não tem export de pathfind; o carregador precisa aceitar áreas sem
  navegação.
- A regra de escolha entre `_m`/`_f`, `_a`/`_a2`/`_v` e LODs de textura ainda
  não foi confirmada no binário.
- As 113 referências de modelo sem recurso (sobretudo `_ll`) ainda precisam de
  confirmação como opcionais ou conteúdo não instalado.
- O `.opf` é convertido em triângulos e primitivas em memória, mas o bloco
  binário "cooked" não é interpretado. Os `.phy` dos modelos já são lidos e
  integrados à colisão da área em `area_collision`.
- O campo `.phy` `6240` e o `6076` como escala de build permanecem sem
  semântica confirmada; ambos são ignorados na geometria.
- A escala de modelo diferente de 1,0 não pôde ser validada contra o `.opf`
  (todos os 584 atores-modelo têm escala 1,0); ela é aplicada por hipótese.
- A prioridade entre `modelhierarchies.erf` de módulos/DLCs com o mesmo nome
  `.phy` ainda precisa de confirmação no binário; no core, ambiente e
  modelhierarchies não colidem.
- A busca por literais `ARL`/`NAVI` no binário não encontra as tags de tipo; o
  loader do GFF4 compara IDs numéricos. Confirmar `AreaGridData` exige seguir
  os labels 3086–3120 no código, não uma busca por string.
- Os objetos do `.are` são lidos como metadados: templates (`.utc`/`.utp`),
  geometria de triggers e o talk table das locstrings ainda não são
  resolvidos.
- A instalação original permaneceu somente leitura.

## Próximo alvo

1. Confirmar no binário a semântica de `AreaGridData` e dos links de navegação.
2. Confirmar no binário a prioridade entre módulos/DLCs com o mesmo nome de
   `.phy` e evoluir `area_scene` para o carregador do runtime.
3. Confirmar no binário o tratamento de `_ll`, `_a`/`_a2`/`_v` e LODs.
4. Correlacionar `.rml`, `gpu.rim`, `.arl`, `.opf` e `.phy` com o Resource
   Manager do binário.
5. Resolver os templates dos objetos de área (`.utc`, `.utp`, `.utt`, `.utm`)
   e o talk table das locstrings.
