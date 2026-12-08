# Fase 29 — Vinculação de atores de cutscene

## O que o `.cut` declara (fato observado)

`100082_morrigan_enters.cut` traz 7 atores, todos com `template = 'tools_null'`:

```
MASTER, Primary Camera, OWNER, PLAYER, HENCHMAN 1, HENCHMAN 2, HENCH:gen00fl_dog
```

- Slots de papel (`MASTER`/`OWNER`/`PLAYER`/`HENCHMAN n`/câmeras) são
  preenchidos pelo runtime a partir da party e do estado da cena — não têm asset.
- Slots prefixados (`PREFIXO:tag`) ou tags puras de objeto (`urn200cr_…`,
  `gen00fl_dog`) apontam para um objeto da área.
- Slots restantes sem `.utc` são câmeras/shots/VFX do próprio filme (`final`,
  `behind`, `side`, `lookat`, `Camera 2`, `VFX 1`, `locked`, `14782`).

## Cadeia de vínculo

1. Template `.utc` — `<tag>.utc` existe diretamente (`gen00fl_dog.utc`), ou o
   template vem da **lista de objetos da área** (`Tag → TemplateResRef`), porque
   tags de instância (`urn200cr_cultist_patrol_1`) não são resrefs.
2. `Appearance Data → Appearance_Type` (ex.: 35).
3. `apr_base.gda` (GFF4): `10003` lista de linhas, `10005` id, `10006` nome,
   `10010` modelo. Linha 35 = `Dog, Party Member` → `C_DOGa`.
4. Malhas `C_DOGa_0.mmh`, `_1`, `_2`, `_3` (variantes `_ll` via
   `resolve_variant`, fase 28).

`C_DOGa.mao` é **XML de material**, não a lista de malhas — o `.mao` só descreve
texturas/semânticas.

## Resultado

- `src/dao_port/appearance.py`: leitor de `apr_base.gda` (91 linhas).
- `src/dao_port/actor_binding.py`: `classify_actor()`, `bind_actor()`,
  `bind_actors()`, `area_template_map()`; motivos `role`, `scene`, `part-model`,
  `bound`, `needs-area`, `missing-utc`/`no-mesh`.
- Varredura `native/tools/check_actor_binding.py`.

Números (instalação retail):

| recorte | resultado |
|---|---|
| 60 `.cut` | 707 slots: `role` 382, `no-mesh` 146, `missing-utc` 111, `bound` 68 |
| 120 `.cut` + objetos de `urn200ar_ruined_temple.are` | `role` 757, `part-model` 300, `scene` 201, **`bound` 104**, `needs-area` 23, `no-mesh` 1 |

## Incertezas registradas

- **`part-model` (300)**: linhas humanoides têm `10010` vazio (`Human`, `Dwarf`);
  o corpo é montado por partes (cabeça/raça/armadura), não por uma malha única.
  A montagem de partes não está implementada.
- **`needs-area` (23)**: o vínculo depende de saber *em qual área* a cutscene
  toca; a associação `.cut → área` ainda não é derivada do módulo.
- `no-mesh` (1 caso em 120) e `missing-utc` restantes são tags de objeto cujo
  template não está na área usada no teste, não ausência de dados.
- Porte nativo (C++) dos leitores `apr_base.gda` + vinculação: **pendente**;
  o oráculo Python vem primeiro para fechar os fatos.

## Associação `.cut → área` (inferência por tags)

`ARE` não tem lista de cutscenes e o `.cut` não grava a área, e todos os `.cut`
moram em `modules/single player/data/designercutscenes.erf` (o container não
separa módulo). A associação só existe nos dados: tags de instância
(`urn200cr_cultist_patrol_1`) aparecem nas listas de objetos de uma ou poucas
áreas.

- `build_area_tag_index()` lê os 346 `.are` (11618 tags em ~3 s) e monta
  `tag → áreas`.
- A ambiguidade é comum (2 áreas com as mesmas tags), mas as áreas
  duplicadas dão **o mesmo `TemplateResRef`** para a tag, então
  `union_template_map()` funde os candidatos (top 5) em vez de escolher um
  vencedor.
- 43 dos 346 `.are` não são legíveis: ficam em `Addins/dao_prc_*` com payload
  V2.2 (magic inválido `'Q\x8cJ8'`) — protegidos por política, não por bug.

Com a área inferida, o `needs-area` cai de 23 para 5 nos primeiros 120 `.cut`
(e os 5 restantes estão nessas áreas de DLC).

## Varredura completa (todos os `.cut`)

```
cuts: 3698, actor slots: 39786, unreadable cuts: 542
  role: 15969        (papéis de runtime)
  part-model: 10372  (humanoides montados por partes)
  scene: 9869        (câmeras/shots/VFX do filme)
  bound: 2706        (template → aparência → malha)
  needs-area: 654    (tags ausentes dos 303 `.are` legíveis)
  no-mesh: 96        (modelo nomeado sem malha no disco)
  unknown-appearance: 75
  protected-template: 45
```

Os 542 `.cut` ilegíveis são os de DLC V2.2 (`missing GFF signature`).

## Porte nativo e paridade

`ResourceManager::resolve_variant`, `dao::world::AppearanceTable`,
`dao::world::bind_actors` e a ferramenta `dao-actors` reproduzem o oráculo em
C++. `native/tools/compare_actors.py` roda `dao-actors --scan --verbose` e
recalcula o digest FNV-1a64 de cada `.cut` no Python:

```
checked 3156, mismatches 0
```

(3.156 = 3.698 menos os 542 `.cut` de DLC V2.2, pulados dos dois lados.)
