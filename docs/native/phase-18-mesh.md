# Núcleo nativo — Fase 18: malhas `.msh`

## Escopo

Esta fase adiciona o primeiro leitor de geometria: `MESH V0.1` (`.msh`). O
leitor expõe vértices, índices, declaração de vértice Direct3D 9, *strides*,
contagens e *bounds* de cada chunk. Nenhuma textura, material ou shader é
carregado ainda; a fase seguinte (primeira cena renderizada) consumirá estes
dados.

O leitor nunca escreve no payload e nunca decide formato por extensão: valida
`file_type == MESH` e `type_version == V0.1`.

## Correção no leitor GFF4: listas por referência

A investigação dos `.msh` revelou um erro no leitor GFF4 compartilhado. As
listas de structs com o flag `0x2000` (`FLAG_REFERENCE`) usam **uma única
indireção**: o campo aponta diretamente para o bloco precedido de contagem e
cada elemento do bloco é um ponteiro relativo para a struct.

O leitor tratava esse caso como se houvesse duas indireções (campo → ponteiro →
ponteiro), o que fazia os chunks de `.msh` decodificarem como lista vazia e
produzia leituras fora dos limites em algumas variantes (por exemplo
`blk_01_0.msh`). A correção vale para:

- `src/dao_port/gff4.py`: `_Reader._struct_field` e `locate_list`;
- `native/src/gff4/gff4.cpp`: `struct_field`, o caminho de listas escalares e
  `locate_list`.

Regra final, idêntica nos dois leitores:

- lista **inline** (`0x8000 | 0x4000`): o campo guarda um ponteiro relativo para
  o bloco; os elementos ficam no próprio bloco;
- lista por **referência** (`0x8000 | 0x4000 | 0x2000`): o campo aponta para o
  bloco; cada elemento do bloco é um ponteiro relativo para sua struct.

As listas genéricas por referência (`0xA000`) já usavam a indireção simples e
não mudaram. `.phy` (campo `6077`) e `.mmh` (campo `6999`) continuam corretos.

## Layout observado de `MESH V0.1`

Topo da árvore:

| Label | Campo |
|---|---|
| `2` | nome da malha |
| `8021` | lista de chunks (`chnk`), structs por referência |
| `8022` | buffer de vértices (`uint8` list) |
| `8023` | buffer de índices (`uint8` list) |
| `8032` | `uint32` (0 em todas as amostras) |
| `8033` | `uint8` (0 em todas as amostras) |

Chunk (`chnk`):

| Label | Campo |
|---|---|
| `2` | nome do chunk |
| `8000` | *stride* do vértice em bytes |
| `8001` | contagem de vértices |
| `8002` | contagem de índices |
| `8003`–`8005` | zero em todas as amostras |
| `8006` | deslocamento em **bytes** do vértice (alinhado a 16) |
| `8007` | zero em todas as amostras |
| `8008` | contagem de vértices alternativa (`== 8001` em todas as amostras) |
| `8009` | início do índice em **elementos** |
| `8011` | lista de streams (vazia nos `.msh` de PC) |
| `8020` | `bnds`: mínimo (`8017`), máximo (`8018`), esfera (`8019`) |
| `8025` | `decl`: lista inline de declarações de vértice |
| `8034` | largura do índice (`1` = 16 bits) |

Declaração (`decl`):

| Label | Campo |
|---|---|
| `8026` | stream |
| `8027` | deslocamento dentro do vértice |
| `8028` | tipo Direct3D (`D3DDECLTYPE`) |
| `8029` | uso (`D3DDECLUSAGE`) |
| `8030` | método |
| `8031` | índice de uso |

O terminador da declaração tem `8028 == 0xFFFFFFFF` e é descartado.

## Multi-chunk

Os buffers `8022`/`8023` são únicos por malha; cada chunk fatia o buffer:

- `vertex_offset` (`8006`) é um deslocamento em **bytes**, alinhado a 16;
- `index_start` (`8009`) é um deslocamento em **elementos** de índice;
- os índices são locais ao chunk (sempre começam em 0).

Em 1.500 malhas amostradas, 132 têm mais de um chunk (até 414). Todas as fatias
foram decodificadas e validadas. Malhas de um único chunk têm
`8006 == 8009 == 0`.

Os buffers são preenchidos até o próximo múltiplo de 16 bytes, incluindo 16
bytes inteiros quando já alinhados; por isso o tamanho do buffer não é igual a
`stride × vértices`. Use as contagens, não o comprimento da lista.

## Tipos de declaração observados

Todos os `.msh` de PC amostrados usam apenas três tipos:

| `8028` | Nome | Componentes | Bytes |
|---|---|---|---|
| `2` | `float3` | 3 | 12 |
| `15` | `float16_2` | 2 | 4 |
| `16` | `float16_4` | 4 | 8 |

Pares `(uso, tipo)` observados em 400 malhas:

```text
(0, 2)   posição float3
(0,16)   posição float16_4
(3,16)   normal
(5,15)   texcoord float16_2
(6,16)   tangente
(7,16)   binormal
(10,16)  cor
```

Strides observados: 40, 24, 28 e 8 bytes.

O decodificador também entende os demais tipos Direct3D 9 (`float1/2/4`,
`d3dcolor`, `ubyte4`, `short2/4`, variantes normalizadas, `udec3`, `dec3n`),
mas eles não aparecem no conteúdo de PC analisado.

## `CURV` está em `.cut`, não em `.msh`

A curva de animação `CURV` **não** faz parte de malha nem de modelo. A varredura
de `.rml`, `.phy`, `.msh` e `.mmh` não encontrou os labels `5370`, `5371`,
`5380` nem `5354`. Eles aparecem em `.cut` (`CUT V1.0`):

| Struct | Labels |
|---|---|
| `CURV` | `5350` constante `float32`, `5351` lista de `VERT`, `5352` lista de `TRAN` |
| `VERT` | `5370` tempo, `5371` valor |
| `TRAN` | `5380` tipo `uint8`, `5381`/`5382` pontos de controle `VERT` |

`n_tran = n_vert − 1`. Tipos de tangente observados: `0`, `1` e `2`. O campo
`5354` (console) não aparece no PC. A leitura de `.cut` fica para a fase de
animação/cutscene; esta fase apenas registra o fato.

## Validação

- `tests/test_mesh.py` cobre leitura de um chunk sintético, rejeição de
  `file_type` diferente e buffer truncado.
- `native/tests/mesh_tests.cpp` cobre os mesmos três casos no núcleo nativo.
- `tests/test_gff4.py` e `native/tests/gff4_values_tests.cpp` ganharam um caso
  de lista de structs por referência, que falhava antes da correção.
- `tests/test_phy_scene.py` foi alinhado ao layout real: `6077` é uma lista
  `uint8` **sem** referência (`0x8000`), e o bloco de contagem segue a mesma
  regra de lista inline.
- Varredura real: 800 malhas legíveis, 0 erros, 0 índices fora de faixa, 0
  *bounds* divergentes, 0 posições não finitas; 1.500 malhas com 132
  multi-chunk válidas.
- Paridade de digest: `native/tools/compare_meshes.py` compara o FNV-1a 64
  canônico entre Python e C++ por `(container, entrada)`. Amostra de 300: 300
  checks, 0 falhas.

Digest FNV-1a 64 (idêntico nos dois leitores): nome da malha, `flags`,
`flag_byte`, número de chunks; por chunk, nome, `(stride, vc, ic, voff,
istart, index_width)`, contagem e entradas da declaração, marcador de bounds +
10 `float32`, comprimento + bytes da fatia de vértices, comprimento + bytes da
fatia de índices.

## Ferramentas

```bash
# uma malha
native/build/dao-mesh "<arquivo>.msh" --pretty

# resolver pelo índice do jogo
native/build/dao-mesh "<root>" --resource amn100d_10_0.msh

# varrer todas as malhas legíveis
native/build/dao-mesh "<root>" --scan -v
```

## Limites

- Nenhuma textura, material, shader ou skinning é aplicado; só geometria e
  declaração de vértice.
- A semântica de `8032`/`8033` é desconhecida (0 em todas as amostras).
- `8011` (streams) está vazio nas malhas de PC analisadas; não foi investigado
  se existe variante com múltiplos streams.
- Os *bounds* são lidos como metadados; não são recalculados nem usados para
  culling.
- A ordem de desenho dos chunks não foi confirmada no binário.

## Próximo

1. Primeira cena renderizada: escolher um modelo, montar vértices/índices,
   carregar material e textura `.dds`, e desenhar com um backend (SDL/Vulkan).
2. Ler `.mmh` (hierarquia de modelo) e `.mao`/`.ani` para *skinning* e
   animação, preservando a ordem da palette de ossos.
3. Ler `.cut`/`CURV` para cutscenes, mantendo o runtime headless como
   referência.
