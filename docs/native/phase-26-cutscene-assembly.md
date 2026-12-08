# Fase 26 — Montagem de cutscene (`.cut` → `.cub` → `.ani`)

Status: montagem implementada (Python + nativo). Resolve um `.cut` até os clipes
`.ani`, monta um *plano* jogável e amostra os canais num instante `t`. Ainda não
compõe o bind de esqueleto nem associa nós do `.cub` a atores.

## O que faz

Dado um stage `.cut`:

1. lê o stage (`cutscene.py`) — tag, duração, `.cub`, atores e curvas;
2. resolve o `.cub` (`cub.py`) — nós, clipes, pesos e links;
3. resolve cada clipe `.ani` do `.cub` (`animation.py`) — duração, canais, digest;
4. monta um `CutScenePlan` com nós (nome, clipe, peso, links, resumo do clipe),
   atores (tag, template, índice) e a lista de clipes ausentes;
5. amostra: `sample_at(plan, t)` devolve `(nó, canal, tipo, valor)` de todos os
   clipes; `timeline(plan)` devolve a união ordenada dos tempos de keyframe.

Nada é inferido sobre qual nó do blend tree pertence a qual ator: nós e atores
são reportados como os arquivos declaram, e clipes que não resolvem entram em
`missing` (sem abortar a montagem).

## Contrato de digest

Dois digests FNV-1a64, idênticos em Python e C++:

- **plano**: tag, duração, arquivo/nome do `.cub`, e por nó nome/clipe/peso/4
  links (+ presença, duração e nº de canais do clipe), lista de `missing` e os
  atores (tag/template/índice).
- **amostras em `t`** (0,5 s por padrão): contagem e, por amostra, índice do nó,
  nome do canal, tipo (`rotation`/`translation`) e os componentes (4 ou 3).

## Ferramentas

```bash
native/build/dao-assemble "<root>" --cut 100082_morrigan_enters.cut --verbose
native/build/dao-assemble "<root>" --scan --limit 50
PYTHONPATH=src .venv/bin/python native/tools/compare_assembly.py "<root>" --limit 10
```

`dao-assemble --cut` imprime tag, duração, `.cub`, nº de nós/clipes/ausentes,
atores, `plan=<digest>` e `samples@T=<digest>`.

## Validação

- `100082_morrigan_enters.cut`: 63 nós, 62 clipes resolvidos, **0 ausentes**, 7
  atores; 7.129 amostras de canal em `t=0,5`; 4.601 tempos distintos na timeline;
  `plan=0475b5ed5e9441cb`, `samples@0.5=e9d5929601196718` (Python = nativo).
- `compare_assembly.py` sobre os cutscenes reais: digests de plano e de amostras
  idênticos (0 divergências). O lado Python é lento (~20 s por cutscene, pois
  decodifica dezenas de `.ani`), por isso o comparador aceita `--limit`.
- Testes: `tests/test_cutscene_assembly.py`.

## Em aberto

- Compor os canais sobre o bind do esqueleto (reaproveitar `skinning`/`pose`).
- Associar os nós do `.cub` aos atores (hoje o plano lista ambos em paralelo).
- Tocar/emitir a cena: render offscreen headless (posição de câmera via `CURV`).
