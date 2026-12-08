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
