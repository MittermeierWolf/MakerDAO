# Fase 28 — Variantes de recurso (`_ll`, `_lowlod`, `_m`/`_f`)

Inventário do índice da instalação retail (225.128 nomes):

| sufixo | total | extensões observadas |
|---|---|---|
| `_m` | 59.540 | `.fxe` 59.345 (DLC V2.2 protegido), `.utc` 32, `.cub` 32, `.cut` 32 |
| `_f` | 516 | `.fxe` 289, `.mao` 46, `.utc` 44, `.mor` 27 |
| `_ll` | 5.170 | `.mmh` 2.581, `.phy` 2.581, `.dds` 8 |
| `_lowlod` | 2.928 | `.dds` 2.928 |

## Fato observado

Nenhum dos 2.581 `_ll.mmh` e nenhum dos 2.928 `_lowlod.dds` possui
contrapartida sem sufixo no índice. Esses 5.509 recursos só são alcançáveis
pedindo explicitamente a variante; um resolvedor que só tenta o nome literal
reporta "não encontrado" para todos eles.

## Correção (fase 31)

A hipótese de "LOD baixo" para `_ll` **não se sustenta**: não existe nenhum par
`X.mmh`/`X_ll.mmh` na instalação — 2.581 `_ll.mmh` sem base e 16.529 `.mmh`
sem `_ll`, zero interseções nas duas direções. `_ll` é um nome distinto (outra
classe de asset, provavelmente props já de detalhe reduzido), não uma variante
alternativa de outra malha. O mesmo vale para as 2.928 `_lowlod.dds`
(verificado do mesmo jeito). O resolvedor continua útil — sem ele esses
recursos são inalcançáveis — mas **não** implementa troca de LOD.

## Implementação

- `variant_candidates(name, gender, lod)` devolve a ordem mais específica →
  genérica: `_ll_m`, `_ll`, `_lowlod_m`, `_lowlod`, `_m`, nome puro (sem
  duplicatas; `lod` casa por prefixo `low`, então `low`/`lowest` valem).
- `ResourceManager.resolve_variant(name, gender=None, lod=None)` tenta cada
  candidato na ordem e devolve a primeira resolução com vencedor.
- `native/tools/check_variants.py <root>` varre `_ll.mmh`, `_ll.phy` e
  `_lowlod.dds` e falha se o vencedor não for a própria variante.

## Incerteza registrada

A ordem escolhida (variante explícita antes do nome genérico) é uma inferência
de engenharia, não uma observação de runtime: o pedido "lod baixo" deve vencer
sobre o asset genérico. Onde os dois existem (nenhum caso nos `.mmh`/`.dds`
acima) a decisão precisa de confirmação por observação.

Os 59.345 `.fxe` com `_m` são payloads de DLC V2.2 criptografados: permanecem
opacos e ficam fora da varredura.
