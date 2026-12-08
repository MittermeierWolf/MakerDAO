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

## Render de um quadro (`dao-view --cut`)

`dao-view` aceita `--cut <name.cut> [--node <i>]` e escolhe o clipe do `.cub`
(primeiro nó com clipe ou o índice pedido), compondo-o sobre o bind do esqueleto
e deformando o mesh — o mesmo caminho de `--anim`, mas com o clipe vindo da
cutscene:

```bash
native/build/dao-view "<root>" --model c_doga_0 --cut 100082_morrigan_enters.cut \
    --node 11 --time 0.4 --offscreen dog.bmp
# cutscene  cub 100082_morrigan_enters.cub node transition_80_2 clip c_dog.tailwag_exit.ani
# animation c_dog.tailwag_exit.ani t=0.4/0.666667
# wrote "dog.bmp" (640x640, 6663 vertices, 9272 triangles)
```

O modelo ainda é **escolhido fora do `.cut`**: os atores do stage são placeholders
de encenação (`tools_null` neste arquivo: `MASTER`, `Primary Camera`, `OWNER`,
`PLAYER`, `HENCHMAN 1/2`, `HENCH:gen00fl_dog`), então o vínculo nó↔ator não está
no arquivo. Para o clipe `c_dog.tailwag_exit.ani` o par completo é
`c_doga_0.mmh` (rig de 81 nós, casa 79/79 canais) + `c_dog_0.msh` (referenciado
pelo próprio `.mmh`).

Evidência visual: quadros em t=0,00/0,20/0,40/0,60 s do clipe mostram o cão
íntegro e com movimento contínuo (sem rasgos, colapso ou troca de escala),
conferidos por inspeção das imagens em `native/build/scratch/cutscene_dog*`.

## Em aberto

- Associar os nós do `.cub` aos atores: o `.cut` só traz tags de encenação
  (`tools_null`), então o modelo precisa vir do template de área/objeto.
- Câmera via `CURV` (posição/orientação por tempo) e reprodução contínua — o
  viewer mostra quadros estáticos.
