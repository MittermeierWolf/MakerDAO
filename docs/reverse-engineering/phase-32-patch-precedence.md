# Fase 32 — Precedência de patches e perguntas de ordem

## O que foi medido

Antes de mexer em política de resolução, três perguntas abertas foram
respondidas com dados da instalação, não por inferência.

### 1. `packages/core/data` × `modules/<m>/data`

**Não colidem nunca.** Varrendo os 225.128 nomes do índice, **nenhum** nome tem
candidato simultâneo nas camadas `packages` e `modules` (0 amostras em 250
tentativas; zero no índice inteiro). A afirmação copiada do conversor do recomp
— "packages/core/data é varrido antes de modules/<m>/data, então vence no
empate" — é verdadeira mas **irrelevante**: nunca há empate entre essas duas
camadas, porque o conteúdo é disjunto por construção (core em packages, área em
modules).

Consequência: não se mexeu na ordem `packages` (100) × `modules` (200). Mover
esses números teria mudado vencedores por especulação.

### 2. Talk tables

`modules/single player/singleplayer.cif` + `en-us` seleciona **40 tabelas**,
**237.587 strings**, e o merge reporta **0 conflitos** (base e `_f`). Ou seja, a
ordem de merge não altera nenhum texto nesta instalação; nenhuma tabela
sobrescreve strref de outra com texto diferente. A ordem continua determinística
e documentada, mas não é um risco atual.

### 3. Patches: aqui havia um defeito real

`candidate_order` desempatava por caminho alfabético. Entre
`packages/core/patch/patch000..003.erf` (mesma camada, mesma precedência) isso
escolhia o **patch mais antigo** — `patch001.erf` vencia `patch002.erf`.
Medição:

- **792** nomes aparecem em mais de um `.erf` de patch;
- amostra de 201 nomes com patch mais antigo e mais novo: **169 têm conteúdo
  diferente** entre as duas cópias (`fxm_dra_lit_c.mmh`, `arl000pt_ambient.ncs`,
  …). Os patches são cumulativos: o mais novo carrega a correção.

Correção: `candidate_order` passou a ordenar por número de patch **decrescente**
(`patch_number()` em `resource_index.py`), antes do desempate alfabético e depois
de camada/`Priority`.

Verificação:

- `abi_base.gda` → `packages/core/patch/patch002.erf` (antes: `patch001.erf`);
- `arl000pt_ambient.ncs` → `modules/single player/patch/patch003.erf`;
- `2da_base.gda` → `patch003.erf`, que é o único patch que o contém;
- dos 792 nomes multi-patch, **12** ainda resolvem para um patch não-mais-novo:
  todos os 12 são porque uma camada `Addins` (precedência 300) vence os
  `packages_patch` (150) — comportamento de camada, não de patch.

## Testes

`tests/test_resource_index.py`:

- `test_newest_patch_wins_between_patch_erfs` — patch003 vence 001/002;
- `test_patch_order_is_numeric_not_lexicographic` — `patch10` vence `patch9`;
- `test_patches_still_outrank_base_containers` — patch continua acima da base.

`pytest`: 303. `compare_actors --limit 20`: 0 divergências.

O mesmo critério foi portado para o runtime (`candidate_order_less` em
`native/src/content/resource_index.cpp`, `patch_number()`): 25 nomes
multi-patch resolvidos pelos dois lados produzem **239 linhas idênticas**
(`diff` vazio entre `dao-resource-manager` e `compare_resource_manager.py`).

## O que continua desconhecido

- Se `Addins` deve mesmo vencer `packages_patch` (hoje vence por precedência
  fixa; o único indício de runtime é que conteúdo de DLC convive com o jogo
  base, não que o sobrescreva).
- Onde nascem os 30.767 avisos "N containers tie": são empates dentro da mesma
  camada+precedência, hoje resolvidos por patch e depois alfabeticamente; não há
  evidência de runtime para o desempate alfabético.
