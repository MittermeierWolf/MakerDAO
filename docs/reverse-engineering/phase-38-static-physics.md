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

## Próximos passos

1. Ler o cabeçalho NxuStream completo (versão, contagem de seções) e a tabela de
   seções.
2. Identificar o *shape* do terreno (provavelmente heightfield ou triangle mesh)
   e extrair vértices/índices.
3. Comparar com a geometria de sala (`RML`) para decidir se o "piso ausente" em
   `lak401d` vem daqui (colisão) ou de um modelo não carregado.
4. Só então pensar em usar a física para o movimento do ator.
