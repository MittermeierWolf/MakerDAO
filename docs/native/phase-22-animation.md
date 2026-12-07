# Núcleo nativo — Fase 22: animação (`.ani`, GFF4 `ANI V0.1`)

## Escopo

Lê clipes de animação `.ani`, decodifica as curvas por osso e amostra poses ao
longo do tempo, alimentando a mesma deformação por skinning da fase 20.
Quaternions de 32 bits (animais) e 64 bits (humanoides) estão decodificados e
validados.

## Resolvido — quaternion de 32 bits (fonte: ThedasIO)

Algoritmo confirmado no fonte do ThedasIO (`src/thedas_io/ani/description.py`,
`decode_quat32`) e já implementado em `animation.py` / `animation.cpp`:

- três campos de 10 bits lidos **de cima para baixo** — bits 22, 12 e 2;
- escala `(campo - 512) / (sqrt2 * 511)`;
- os dois bits baixos são o índice da componente **omitida**, reconstruída como
  `+sqrt(1 - soma dos quadrados)`;
- renormaliza quando `|comprimento - 1| > 1e-6` (saturação de campo).

O erro anterior era ler os campos de baixo para cima (2/12/22), o que embaralhava
toda rotação grande e produzia os saltos de ~180° em `root`/`neck01`. Confirmado:
`root` em t=0 e t=1/30 agora é `q` e `-q` (mesma rotação, ~3,6° de diferença);
`c_chicken.wkf` renderiza um frango íntegro com a perna balançando; `p.ani`
segue exato; `compare_animation.py` mantém paridade Python/C++ (0 falhas). Os
saltos de 41–68° que restam aparecem só em pés/canelas e são movimento real
(24 fps). Regressão: `tests/test_animation.py::test_decode_field_order_high_to_low`.

O quaternion de **64 bits** (`kind=4`, 21/21/20 bits, mesmo esquema) segue
pendente de validação com um clipe humanoide.

## Formato

`.ani` é um GFF4 (`GFF V4.0PC  ANI V0.1`) com rótulos *fourcc*. Estrutura:

- struct `anim`: `0xfa5` lista de canais, `0xfa6` nome do clipe, `0xfa9`
  duração em segundos (`float64`).
- canal (struct `node`): `0xfa0` nome (`<osso>_rotation`/`<osso>_translation`),
  `0xfa1` tipo, `0xfa4` trilha.
- trilha: struct genérico → struct `list` → `0xfa4` = lista de quadros.
- quadro: `0xfc3` tempo (`uint16`, fração de 0..65535 da duração) e
  `0xfc4` valor.

O tipo (`0xfa1`) é o tamanho/codificação do valor:

| tipo | significado |
|------|-------------|
| 2 | rotação, quaternion comprimido em **32 bits** (`uint32`) |
| 4 | rotação, quaternion comprimido em **64 bits** (`uint64`) — rigs humanoides |
| 6 | translação, 3 × `float32` |

O nome do canal casa com um nó do esqueleto por nome, sem diferenciar caixa
(`left_calf_rotation` → nó `Left_calf`). Nós sem canal mantêm a pose de bind.

## Quaternion de 32 bits (validado)

"Menor de três": guarda as três componentes que não a maior; a omitida é
reconstruída da restrição de norma unitária.

```
idx  = valor & 3                        # componente omitida (0..3 = x,y,z,w)
g[i] = (valor >> (2 + 10*i)) & 0x3FF    # i = 0,1,2
f(k) = (k - 512) * (sqrt(0.5)/512)      # 10 bits -> ~[-0.7071, +0.7071]
```

As três componentes preenchem `x,y,z,w` em ordem, pulando `idx`; essa posição
recebe `sqrt(1 - Σf²)`. A soma é feita de forma ingênua (soma e depois subtrai),
igual nos dois lados. Sinal: `q` e `-q` são a mesma rotação, então a componente
reconstruída é sempre positiva e a comparação aceita o negativo global.

Confirmado nas curvas paradas: `Spine01`, `tail`, `Throat`, `GOD` e `Root` do
`c_chicken.p.ani` decodificam exatamente para a rotação de bind (`|Δ| ≤ 0.004`).

## Amostragem

`t_seconds = raw_time / 65535 * length`. `sample_channel` limita `t` ao intervalo,
acha os quadros que o cercam e interpola: **lerp** para translação, **nlerp**
(lerp normalizado, com correção de sinal por `dot`) para rotação. Tudo em
`double`.

## Validação

- `tests/test_animation.py` (5 testes) e `native/tests/animation_tests.cpp`:
  decodificação de identidade (`0x80200803` → `(0,0,0,1)`) e de meia-volta em Z
  (`0x80200802` → `(0,0,1,0)`), extremos/meio da amostragem, aplicação da pose
  ao nó certo, nós sem canal mantendo o bind.
- `native/tools/compare_animation.py` (digest FNV-1a64 de nome, duração, canais,
  tempo e valor de cada quadro): **400 clipes, 0 falhas** — é paridade de *bytes*
  entre Python e C++, não prova de que a pose está certa.

## Item aberto: continuidade da pose (bloqueia a renderização animada)

A checagem visual mostrou que a reconstrução do quaternion escolhe o ramo errado
em alguns quadros: em `neck01_rotation` dois keyframes adjacentes decodificam a
rotações ~180° uma da outra (impossível num passo), e o eixo "vira". O resultado
skinnado fica garbled (pescoço/corpo colapsam em alguns tempos). Ou seja, o
comparador de bytes passou mas a deformação animada **não** está correta.

Suspeita: a componente reconstruída (`sqrt`) é forçada positiva; onde o encoder
não dobrou o quaternion para a componente maior positiva, o sinal/ramo fica
errado. Falta determinar como o sinal da componente omitida é codificado (ou se
o `idx` carrega um bit de sinal). Tentativa de "pedra de roseta" descartada:
nenhum `.ani` com 1 único keyframe (pose = bind) entre os 1200 primeiros
varridos, então não há pares (`raw` → quaternion conhecido) prontos por essa via;
a decodificação terá de vir de outra fonte (export `.ani.xml` do Toolset,
observação em runtime, ou um clipe de pose com poucos canais estáticos).
Enquanto isso, `dao-view --anim` existe mas o
resultado não deve ser tratado como pose válida; o bind e as poses estáticas
seguem corretos.

Pendências visuais já corrigidas nesta rodada e mantidas: o `dao-view` agora
**compõe** as poses locais em mundiais antes de deformar e **deforma as normais**
junto com os vértices (sem isso a iluminação ficava presa às normais de bind e a
malha deformada aparecia escura).

## Experimentos adicionais (evidência da ambiguidade)

Sondagem sobre `c_chicken.wkf.ani` (andar) e `c_chicken.p.ani` (pose), comparando
com as rotações de bind do `.mmh`:

- O decoder atual (3×10 bits + `idx` nos 2 bits baixos, preenchendo as três
  componentes menores em ordem natural e reconstruindo a omitida com `+sqrt`) é
  **exato** para o bind e para `p.ani` (saltos ≤ 2,5°). Só a rotação grande falha.
- `left_calf` é rotação pura em X (grupos 1 e 2 fixos em 512). A componente salta
  0,26→0,58 entre quadros (≈30°→71° em ~1/24 s): movimento rápido real, não erro.
- `root` alterna entre duas famílias de valores guardados: `g≈(145,154,156)` com
  `idx=3` e `g≈(145,868,868)` com `idx=1/2`. As componentes y,z guardadas trocam
  de sinal (±356 em torno de 512) e a rotação salta ~180°, periodicamente — não é
  movimento.
- Os 2 bits baixos **não** são o índice da componente omitida: concordam com a
  escolha de uma DP de continuidade em só 1,5%. Reconstruir sempre `w` (x,y,z
  guardados) melhora as pernas (137°→41°) mas não corrige `root`: o flip de sinal
  está nos próprios dados guardados.
- Uma DP sobre 8 candidatos por quadro (qual componente é omitida × sinal),
  minimizando a variação angular, **elimina** os flips de 180° de `root`/`neck01`
  e deixa só saltos de 41–56° em pés/canelas, simétricos L/R (provavelmente
  movimento real). É um heurístico de continuidade, não a regra do codificador.

Conclusão: falta o **bit de sinal / a regra de índice** (os 2 bits não
explicados). Caminhos para fechar: despejar a rotação de um osso em runtime num
tempo conhecido, ou um export `.ani.xml` do Toolset para dezenas de quadros e
casar com os inteiros. Até então, `dao-view --anim` avisa e não deve ser tido
como pose correta.

## Resolvido — quaternion de 64 bits (humanoides)

Rigs humanoides (ex.: `c_ash.*.ani`) usam `kind=4`, valor `uint64`, com o mesmo
esquema do de 32 bits em precisão maior: campos de **21/21/20 bits** de cima para
baixo (bits 43/22/2), escala `(campo - centro) / (sqrt2 * (centro - 1))` com
`centro = 2^(bits-1)`, índice nos 2 bits baixos e componente omitida
reconstruída positiva + renormalização. Há também o variante de 48 bits
(`kind=3`, três partes de 16 bits, posição omitida nos bits baixos das duas
primeiras). Implementados em `animation.py` (`decode_quat64`/`decode_quat48`) e
`animation.cpp`.

Validação: `0x80000400001FFFFF` (padrão de identidade) decodifica em `(0,0,0,1)`;
`c_ash.p.ani` e `c_ash.rdy.ani` (64 bits) ficam com salto máximo ~3°/2° entre
keyframes; `compare_animation.py` passa a comparar os clipes de 64 bits
(`unsupported_64` = 0, 0 falhas). Cruzamento absoluto com um dump do Blender de
`c_ash.p` (88 ossos, 259 quadros, 22.704 comparações de rotação relativa entre
quadros consecutivos): erro médio 0,07°, pior 1,18°. Regressão em
`tests/test_animation.py::test_decode_quat64_identity`. Os saltos grandes que
restam em `c_ash.abilities.ani` são de canais de 32 bits e são movimento real
(pose de habilidade).

## Arquivos

- `src/dao_port/animation.py`, `tests/test_animation.py`
- `native/include/dao/world/animation.hpp`, `native/src/world/animation.cpp`,
  `native/tests/animation_tests.cpp`
- `native/tools/dao-anim.cpp`, `native/tools/compare_animation.py`
- `native/tools/dao-view.cpp` (`--anim`/`--time`)
