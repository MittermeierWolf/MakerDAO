# Núcleo nativo do port

Implementação nativa em C++20. O Python em `src/dao_port` continua sendo o
oráculo de engenharia reversa e a referência de validação; o código que vai
executar o jogo mora aqui.

## Estado

- camada de containers ERF/RIM V2.0, V2.1 e V2.2 (`dao_core`);
- leitura de payload por entrada, com inflate zlib para entradas V2.1;
- leitor GFF V3.2 (`ARE`, `.utp`, `.utc`, ...) com structs, fields, locstrings
  e listas;
- leitor da estrutura GFF V4.0 (`CIF`, `ARL`, `RML`, `PHY`): cabeçalho,
  templates e declarações de campo, sem decodificar valores;
- scanners `dao-container-scan`, `dao-area-scan` e `dao-gff4-scan`, dumper
  `dao-gff3-dump`;
- testes nativos dos layouts de container, GFF3 e estrutura GFF4, incluindo
  casos de erro.

## Build

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

O build usa `zlib` para descomprimir entradas V2.1.

## Uso

```bash
native/build/dao-container-scan "<root>" --json
native/build/dao-container-scan --list "<root>/packages/core/env/lak100d/lak100d.rim"

native/build/dao-gff3-dump "<file.are>" --summary
native/build/dao-area-scan "<root>" > areas.tsv
native/build/dao-gff4-scan "<root>" > gff4.tsv
```

Os scanners leem apenas cabeçalhos, tabelas e os payloads `.are` em memória.
Nada é extraído para disco e nada é escrito dentro da instalação.

## Validação

`dao-area-scan` emite uma linha por área (contagens por tipo e um digest FNV-1a
da árvore GFF3). O mesmo digest pode ser gerado pelo oráculo Python:

```bash
PYTHONPATH=src .venv/bin/python native/tools/compare_gff3_hash.py "<root>" > python.tsv
native/build/dao-area-scan "<root>" > native.tsv
diff native.tsv python.tsv

PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_structure.py "<root>" > python4.tsv
native/build/dao-gff4-scan "<root>" > native4.tsv
diff native4.tsv python4.tsv
```

## Próximas camadas

1. Decodificar valores GFF V4.0 (escalares, referências, listas, `generic`).
2. Templates de objeto (`.utc`, `.utp`, `.utt`, `.utm`) e talk table.
3. `.opf`/`.phy` e carregador de área nativo.
4. Índice e resolução de recursos.
