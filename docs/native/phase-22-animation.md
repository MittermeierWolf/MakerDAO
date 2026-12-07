# Núcleo nativo — Fase 22: animação (`.ani`, GFF4 `ANI V0.1`)

## Escopo

Lê clipes de animação `.ani`, decodifica as curvas por osso e amostra poses ao
longo do tempo, alimentando a mesma deformação por skinning da fase 20. Animais
(quaternions de 32 bits) estão completos e validados; rigs humanoides (64 bits)
ficam registrados como item aberto.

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
| 4 | rotação, quaternion comprimido em **64 bits** (`uint64`) — rigs humanoides; **não decodificado ainda** |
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

## Item aberto: quaternion de 64 bits

Rigs humanoides (ex.: `c_ash.*.ani`, `bronto.*.ani`) usam `kind=4`, valor
`uint64`. Fatos observados, ainda sem decodificação confirmada:

- ossos parados (ex.: `god_rotation`, `ashleftsneer`) têm valores como
  `0x8000040000200003` e `0x80000400001FFFFF`, que diferem só nos bits baixos;
- o padrão sugere componentes em torno de `0x80000`/`0x1FFFFF` (≈ 2^19/2^21),
  mas nenhum recorte testado (3×20/21 bits, 4×16 bits, ordens e sinais) casou
  com as rotações de bind de forma consistente.

Enquanto não for decodificado, `parse_ani`/`read_ani_bytes` levantam
`UnsupportedAnimation` (não produzem pose errada) e o comparador conta esses
clipes como `unsupported_64`.

## Arquivos

- `src/dao_port/animation.py`, `tests/test_animation.py`
- `native/include/dao/world/animation.hpp`, `native/src/world/animation.cpp`,
  `native/tests/animation_tests.cpp`
- `native/tools/dao-anim.cpp`, `native/tools/compare_animation.py`
- `native/tools/dao-view.cpp` (`--anim`/`--time`)
