# Fase 38 — Física estática do ARL é PhysX *NxuStream*

O `.arl` guarda, dentro do grid de navegação (`3020 -> 3110 -> 3744`), um bloco
de **física estática** (`3745`). Medido em `lak401d`: 1.062.929 bytes com valores
0..255 (é um blob, não uma lista de triângulos).

## Cabeçalho observado

```
00000000  11 38 10 00  89 49 0f 00  4e 58 55 53 54 52 45 41 4d 00 00 10 01 00 00 67 00 00 00 ef cd ab 00 00
```

| offset | leitura | valor | interpretação |
| --- | --- | --- | --- |
| 0 | `u32` | 1.062.929 | tamanho total do blob (== tamanho da lista) |
| 4 | `u32` | 1.001.865 | tamanho restante / payload (`total - 61064`? ainda não fechado) |
| 8 | ASCII | `NXUSTREAM\0` | **magic do PhysX NxuStream** |
| 18 | `u32` | `0x00011001`? (bytes `00 10 01 00`) | versão / flags do stream |
| 22 | `u32` | 103 | contagem de objetos/seções |
| 26 | — | `ef cd ab 00` | marcador (`0xABCDEF`) antes dos dados |

O magic `NXUSTREAM` é o formato de serialização do **Ageia/PhysX 2.x**
(`NxuStream` / `NxStream`). Ou seja: a colisão estática de DAO é uma cena PhysX
serializada, não um `.phy`/`.opf` nosso nem uma lista de triângulos.

## Consequências

- Não existe atalho: para ter colisão (e possivelmente o piso sólido que falta em
  `lak401d`) é preciso ler o NxuStream: cabeçalho, tabela de seções, e os
  descritores de *shapes* (heightfield? triangle mesh? boxes?).
- O campo `3094` (abstract sector size 12), `3095` (2.125 setores) e `3096`
  (6.524 ints) no mesmo grid indicam a estrutura de setores usada pela física e
  pela navegação — candidatos naturais a serem lidos antes do blob.
- Nada disso foi interpretado ainda: aqui só está registrado o **que** é o blob,
  com evidência (magic, tamanhos, amostra de bytes). Sem isso, qualquer
  afirmação sobre "chão" seria chute.

## Tabela de objetos (decodificada)

O blob é uma sequência de registros com marcador. O padrão que casa em **2.367
registros** é:

```
ef cd ab 00           marcador de registro
u32  tipo             (9 = TriangleMesh, 38 = ?, 41 = Actor, 95 = Scene, 99 = Physics)
u32  tamanho do payload em bytes
67 45 23 01           marcador de cabeçalho (0x01234567)
u32  comprimento do nome
nome (ASCII, terminado em \0)
payload (tamanho do campo acima)
```

Contagem medida em `lak401d`:

| tipo | registros | nomes |
| --- | --- | --- |
| 41 | 1.873 | `Actor_#` |
| 9 | 246 | `TriangleMesh_#` |
| 38 | 246 | `Box#`/`Capsule#` — colisores por objeto |
| 99 | 1 | `Physics` (1.001.814 bytes) |
| 95 | 1 | `Scene_0` (787.422 bytes) |

Nomes de colisão também aparecem por objeto do nível: `ColNWBox_TVI_smwall_01_0_#`
(181), `ColWBox_tvi_smdoorw_02_0_#` (180), `tvi_pil_09_0.GOB` (239),
`ColNWCapsule_Tvi_pil_09_0_#` (239). Ou seja, a física está indexada pelo próprio
nome da malha de sala — o que explica por que o cenário e a colisão batem.

Cabeçalho de payload dos `TriangleMesh`: primeiros `u32` idênticos entre meshes
(`0, 0, 0xFF00, 0, 0, 0, 0, …`), com o tamanho variando (667 a 4.677 bytes), o
que indica flags + contagens antes dos vértices/índices. Extrair a geometria é o
passo seguinte; ainda **não** foi feito.

## Oráculo em Python

`src/dao_port/physics_stream.py`:

- `stream_header(blob)` → `total_size`, `payload_size`, `version` (`0x00011000`),
  `count` (**26.368** — significado ainda desconhecido; não é número de registros,
  que são 2.367);
- `parse_objects(blob)` → lista de `PhysicsObject(offset, type_id, size, name)`;
- `summarise(...)`.

Validação contra o blob real de `lak401d`: **2.367 registros**, `{'physics': 1,
'triangle-mesh': 246, 'scene': 1, 'actor': 1873, 'box/capsule': 246}`.

Armadilha encontrada: o marcador `ef cd ab 00` também aparece por acaso dentro
dos payloads binários; sem validar o nome (ASCII identificador) aparecem 23
registros falsos com "nome" como `Ó¿,?ò}!?`. O parser agora exige
`^[A-Za-z0-9_.:\- ]{1,64}$` no nome.

Testes: `tests/test_physics_stream.py` (8), incluindo ruído binário que imita o
marcador e nome longo demais.

## Onde estão os vértices (parcial)

Os 246 registros `TriangleMesh_#` **não** contêm floats crus: o payload de 633
bytes (registro de 667 menos cabeçalho/nome) é descritor — os três primeiros
(`TriangleMesh_0/1/2`) começam com os mesmos bytes, e a maior sequência de
floats "de coordenada" encontrada neles é de 3 valores com magnitudes absurdas
(`0.0233`, `4e-20`, `-9e-10`).

O objeto **`Physics`** (payload de 1.001.787 bytes) é outro caso: há triplas de
floats em passo de 12 bytes, por exemplo em offset 5.328:

```
(-4.04, 4.04, 0.15)  (-4.04, -4.04, 0.15)  (-3.02, -2.18, 0.15)
```

Valores dentro da faixa do nível (metros), no mesmo plano (z constante) — cara de
malha de colisão. Conclusão parcial: **a geometria está no objeto `Physics`, e os
`TriangleMesh_#` são descritores**, possivelmente com vértices quantizados
(PhysX *cooked mesh* usa vértices quantizados + páginas de BVH), o que também
explica por que a varredura por floats nos descritores falha.

Ainda não decodificado: início/contagem do array de vértices, formato dos
índices, e o mapeamento descritor → offset no `Physics`. É o próximo passo, e
não vou afirmar "colisão resolvida" antes disso.

## Próximos passos

1. Ler o cabeçalho NxuStream completo (versão, contagem de seções) e a tabela de
   seções.
2. Identificar o *shape* do terreno (provavelmente heightfield ou triangle mesh)
   e extrair vértices/índices.
3. Comparar com a geometria de sala (`RML`) para decidir se o "piso ausente" em
   `lak401d` vem daqui (colisão) ou de um modelo não carregado.
4. Só então pensar em usar a física para o movimento do ator.
