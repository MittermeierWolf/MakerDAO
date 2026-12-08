# Fase 30 — Montagem de corpo humanoide (partes)

## Fato observado

Linhas humanoides de `apr_base.gda` (`Human`, `Dwarf`, …) têm `10010` vazio:
não existe malha única. O corpo é base + uma malha por peça equipada.

Cadeia verificada em `gen00fl_leliana.utc` (Gender 2) e `gen00fl_oghren.utc`:

1. `Equip_ItemList[].TemplateResRef` — ex.: `gen_im_cth_cha_a00`,
   `gen_im_arm_bot_lgt_ltr`.
2. `.uti`: `BaseItem` (38 clothing, 1 boots light, 32 gloves …) e
   `ModelVariation` (14, 9 …).
3. Tabela de variação: `ModelVariation` → `(slot, code, suffix)` nas colunas
   `10007`/`10008`/`10009` (nome da linha em `10006`).
   `clothing_variation` linha 14 = `Robe, Chantry` → `rob`/`cha`/`a`.
4. Malha: `<hm|hf>_<slot>_<code><suffix>_<n>.mmh`, `n ∈ {0,2,3}`.
   `rob`+`cha`+`a` → `hf_rob_chaa_{0,2,3}.mmh`;
   `boo`+`lgt`+`a` → `hf_boo_lgta_{0,2,3}.mmh`.

`bodyparts.gda` é a tabela de slots (`0 Torso arm`, `1 Head hed`, `3 Helmet hlm`,
`4 Gloves glv`, `5 Boots boo`, …), não a lista de peças.

## Escolha da tabela

A tabela sai do próprio tag do item (`gen_im_arm_bot_lgt_ltr`):
`arm` + slot (`bot`) + qualidade (`lgt`) → `boots_light_variation.gda`.
`cth` → `clothing_variation.gda`. A qualidade pedida é tentada primeiro e as
outras qualidades da mesma família depois (tolerância a tags fora do padrão).

## Resultado

- `src/dao_port/body_parts.py`: `VariationTables` (cache por tabela),
  `table_candidates()`, `assemble_equipment()`; `ActorBinding.parts`.
- Leliana: 2 peças / 6 malhas (`hf_rob_chaa`, `hf_boo_lgta`).
  Oghren: 3 peças / 9 malhas (`hm_boo_hvyd`, `hm_arm_hvyd`, `hm_glv_hvyd`).
- Varredura de 120 `.cut`: **318 atores `part-model` montados, 2.073 malhas**.

## Incertezas registradas

- **Corpo base, cabeça e cabelo** não são montados: `HeadMorph` é um `.mor`
  (morph facial) e o corpo base/hair slot não foi identificado. Peças de
  armadura cobrem o tronco, mas um ator sem peça no slot fica incompleto.
- A ordem de fallback entre qualidades é inferência; nos casos testados a
  tabela da qualidade declarada acerta.
- O digest de `compare_actors.py` **não** inclui `parts`, para manter a paridade
  C++/Python enquanto o porte nativo da montagem não existe.
