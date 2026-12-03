# Núcleo nativo — Fase 14: talk table (`TLK`)

## Escopo

Esta fase porta a leitura das talk tables (`TLK V0.2`) e a resolução de
referências de string, que alimentam diálogos, nomes de objetos e locstrings.
Tudo é leitura; a instalação nunca é escrita. Nenhum texto é extraído para
arquivo: as strings ficam em memória, indexadas pelo id numérico.

A instalação tem 811 `.tlk` sob `talktables/`, 29,1 MB no total e 557.037
entradas. Todos os arquivos usam o mesmo esquema GFF4 e são lidos sem erro.

## Esquema

Um `.tlk` é GFF V4.0 com `file_type` `TLK ` e `type_version` `V0.2`. O
struct de topo tem um único campo:

- `19001`: lista de structs do template `STRN` (flags `0xc000`); o campo guarda
  um `u32` relativo para o bloco, que começa com a contagem e segue com structs
  inline de 8 bytes.

Cada `STRN` tem:

- `19002`: `uint32` com o id da string;
- `19003`: `string`, sempre indireta, com um `u32` relativo para uma string
  UTF-16LE prefixada por comprimento em unidades de 16 bits.

O leitor valida `file_type` e `type_version` e rejeita payloads que não tenham
a lista de strings.

## Semântica

- As entradas preservam a ordem do arquivo. O texto é guardado exatamente como
  está no arquivo, incluindo NULs embutidos e finais; não há `strip`.
- `0xFFFFFFFF` é a referência "sem string". Aparece 139.131 vezes na
  instalação, sempre com texto vazio, e é tratado como dado normal. No
  `singleplayer_en-us.tlk` ela responde por 48.687 das 117.318 entradas vazias.
- Duplicatas usam o **último** valor: `text_map()` e `lookup()` percorrem as
  entradas de trás para frente. Na instalação a única duplicata é o sentinela
  `0xFFFFFFFF`, sem textos divergentes, mas a regra fica explícita.
- Strings continuam em UTF-8 depois de `utf16le_to_utf8`; pares substitutos
  isolados viram `U+FFFD`, como o `decode("utf-16-le", "replace")` do oráculo.
  Por isso o digest usa UTF-8, e não Latin-1: há texto russo e polonês.

## Limite de elementos

O `singleplayer_en-us.tlk` tem 194.753 strings, acima do limite genérico de
100.000 do leitor GFF4. O oráculo Python `gff4.read_gff4`/`read_gff4_bytes`
ganhou o parâmetro `max_elements` (default `MAX_ELEMENTS = 100_000`) e
`talk_table` passa 10.000.000. No nativo, `parse_gff4` e
`parse_gff4_selected` também aceitam `max_elements`, mantendo 100.000 como
default; `kTalkMaxElements = 10'000'000` eleva o limite só para talk tables.
Isso evita afrouxar a proteção dos demais formatos.

## Digest

O digest por arquivo é FNV-1a 64 sobre, para cada entrada na ordem do arquivo:

```text
u32le id
u32le tamanho em bytes do texto UTF-8
bytes UTF-8
```

Um arquivo vazio produz o offset basis (`cbf29ce484222325`). O mesmo encoding
está em `src/dao_port/talk_table.py` e em `native/src/content/talk_table.cpp`.

## API e ferramenta

- `src/dao_port/talk_table.py`: `TalkEntry`, `TalkTable`, `read_talk_table`,
  `read_talk_table_bytes`, `text_map`, `lookup`, `summary`, `to_dict`,
  `table_digest`.
- `native/include/dao/content/talk_table.hpp` +
  `native/src/content/talk_table.cpp`: `TalkEntry`, `TalkTable`,
  `read_talk_table`, `read_talk_table_bytes`, `text_map`, `lookup`,
  `unique_ids`, `duplicate_ids` e `digest`.

```bash
native/build/dao-talk-table "<root>"            # TSV por arquivo
native/build/dao-talk-table "<file>" --summary
native/build/dao-talk-table "<file>" --id 71419
native/build/dao-talk-table "<file>" --entries --pretty
```

No modo diretório, o CLI percorre `*.tlk` e imprime
`caminho relativo`, número de entradas, ids únicos e digest. No modo arquivo,
imprime o sumário em JSON, uma consulta por id ou todas as entradas. O resumo
inclui `path`, `entry_count`, `unique_ids`, `duplicate_ids`,
`empty_text_entries` e `digest`.

## Comparador e validação

```bash
PYTHONPATH=src .venv/bin/python native/tools/compare_talk_table.py "<root>"
```

O comparador:

1. lê os 811 arquivos com o oráculo e monta a linha TSV esperada de cada um;
2. roda o binário nativo uma vez e compara as linhas (contagem, ids únicos e
   digest);
3. compara o JSON `--summary` do primeiro, do meio e do último arquivo;
4. compara `--id` para a primeira entrada, a última e o sentinela quando
   presente.

```text
arquivos   811
entradas   557.037
checks     820
falhas       0
nativo     0,33 s
Python     ~6,7 s (inclui leitura e digest de todas as entradas)
```

O maior arquivo, `singleplayer_en-us.tlk`, tem 194.753 entradas, 146.066 ids
únicos, 117.318 textos vazios e digest `e5278de08f6ccc98`; o texto da entrada
71419 e o sentinela também coincidem entre nativo e Python.

## Testes

`tests/test_talk_table.py` cobre ordem das entradas, NUL final preservado,
digest, `lookup`/último vence, `text_map`, ids duplicados, sentinela, resumo,
`to_dict` com e sem entradas, rejeição de tipo/versão e CLI
`--summary`/`--id`.

`native/tests/talk_table_tests.cpp` cobre a mesma leitura de um payload
sintético, o digest conhecido, último vence, ids duplicados, rejeição de
tipo/versão e leitura do disco.

Suíte: 168 testes Python + 14 executáveis nativos.

## Próximo

1. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) para
   ligar criaturas e placeables às locstrings e aos modelos.
2. Expor o talk table no runtime e combinar as tabelas do módulo ativo com as
   dos Addins.
3. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV` do
   recompilado de Xbox 360 antes de portar esses leitores.
