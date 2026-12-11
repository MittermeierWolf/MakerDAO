# Fase 35 — Placeables (props colocados)

Fonte: instalação retail (somente leitura), área de teste
`urn200ar_ruined_temple`.

## O que um placeable é nos dados

Um objeto colocado com `kind = placeable` na `.are` aponta para um template
`.utp`, que é **GFF3** (`UTP V3.28`, não GFF4 — o erro "missing GFF signature"
aparece se você passar o payload para o leitor GFF4). O campo que interessa é
`Appearance` (inteiro), e ele é um **id de linha** de `placeable_types.gda`.

Medido em `urn200ar_ruined_temple.are`: 64 placeables, todos com
`TemplateResRef` preenchido. Em `urn110cr_genitivi`-style fixtures não há nada
especial; o caminho é sempre `.are` → objeto → `.utp` → `Appearance` → tabela.

## `placeable_types.gda`

GFF4, vencedor `packages/core/patch/patch003.erf`, **527 linhas** (ids 0..526),
**525 com modelo** — os ids `0` e `16` são as linhas "Invalid" sem modelo.

| coluna | significado | exemplo |
| --- | --- | --- |
| `10005` | id de aparência usado pelo `.utp` | `225` |
| `10006` | nome de exibição | `Area Transition, Tevinter, Large` |
| `10008` | base da malha, **já com o sufixo de variante** | `PLC_LrgWdDrR_01_0` |
| `10009` | base de animação (`.anb`), vazio na maioria | `prb_wpnstd.anb` |

Exemplos verificados:

- `225` → `PLC_LrgWdDrR_01_0` (porta grande de Tevinter)
- `63` → `PLC_CabinetOrn01_0`, animação `prb_wpnstd.anb`
- `178` → `plc_tevbrazier1_0` (braseiro)

**Armadilha registrada:** `10008` já termina em `_0`. O caminho dos creatures
acrescenta `_<n>` ao nome base; fazer o mesmo aqui gera
`plc_lrgwddrr_01_0_0.mmh`, que não resolve. A regra correta é: usar o valor
como está e só acrescentar `_0` quando ele não terminar em dígito.

As malhas resolvem como `.mmh` (hierarquia + `.msh`), por exemplo
`plc_lrgwddrr_01_0.mmh` em `patch002.erf` e `plc_lrgwddrr_01_0.msh` em
`modelmeshdata.erf`. Extensões medidas (unidades do jogo, ~metros): porta
`2.78 × 3.89 × 0.54`, braseiro `3.03 × 1.59 × 3.03`, baú ornamentado
`1.43 × 0.75 × 1.38`. O `.utp` **não** traz `Scale`; a escala vem do modelo.

## Implementação

Python (oráculo): `src/dao_port/placeables.py`

- `PlaceableTable.from_document/from_bytes/from_manager`, `lookup`,
  `PlaceableType.mesh_names()`.
- `appearance_of(utp)` lê `Appearance` do root GFF3.
- `resolve_placeable(table, appearance)`.

Testes: `tests/test_placeables.py` (6), incluindo o caso do sufixo duplicado.

C++: `native/tools/dao-area-view.cpp`

- `load_placeable_table()` lê a tabela via `dao::gff4::parse_gff4` (colunas
  `10005`/`10008`).
- Flag `--props`: para cada placeable, resolve `.utp` (GFF3), lê `Appearance`,
  busca o modelo, monta a malha e acumula no mesmo renderizador dos creatures,
  com a mesma matriz de colocação (`y_up_to_z_up() * placement`).
- Guardas: coordenadas não finitas e índices fora da faixa de vértices
  descartam o prop em vez de chegar ao rasterizador; texturas com dimensões
  absurdas são recusadas antes do decode.

Validação: `native/tools/compare_placeables.py` compara as linhas
`PROP <tag> <appearance> <model>` do C++ (via `DAO_DUMP_PROPS=1`) com a
resolução em Python, área por área.

## Resultado observado

`--props --limit 10 --distance 20`: personagem e porta grande de Tevinter
renderizados, limpos, no mesmo quadro; 19 materiais (18 texturizados). O
cabeçalho de contagem do `dao-area-view` continua contando apenas creatures —
props aparecem na linha separada `props N with model M`.

## Pendências

- ~~Props fora do enquadramento automático~~: agora a distância automática
  também considera os objetos num raio de 10 unidades do alvo e se afasta o
  suficiente para não ficar dentro deles (`max(2.4*altura, raio+1)`). O alvo
  continua sendo o creature mais próximo do centroide.
- `10009` (`.anb`) é lido para a tabela mas ainda não anima nada: portas e baús
  ficam estáticos.
- Placeables também existem como `sound`/`stage`/`waypoint`; só `placeable` foi
  ligado.
