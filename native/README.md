# Núcleo nativo do port

Implementação nativa em C++20. O Python em `src/dao_port` continua sendo o
oráculo de engenharia reversa e a referência de validação; o código que vai
executar o jogo mora aqui.

## Estado

- camada de containers ERF/RIM V2.0, V2.1 e V2.2 (`dao_core`);
- scanner `dao-container-scan` com saída texto/JSON e listagem de entradas;
- testes nativos dos três layouts e dos casos de erro.

## Build

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

## Uso

```bash
native/build/dao-container-scan "<root>" --json
native/build/dao-container-scan --list "<root>/packages/core/env/lak100d/lak100d.rim"
```

O scanner lê somente cabeçalhos e tabelas de entradas. Nenhum payload é
extraído e nada é escrito dentro da instalação.

## Próximas camadas

1. GFF V3.2 (`ARE`, `.utp`, `.utc`).
2. GFF V4.0 (`ARL`, `RML`, `PHY`) e `.opf`/`.phy`.
3. Índice e resolução de recursos.
4. Carregador de área nativo.
