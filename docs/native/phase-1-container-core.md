# Núcleo nativo — Fase 1: containers ERF/RIM

## Por que C++ agora

Até aqui o código foi Python porque o trabalho era **descobrir e validar
formatos**, não executar o jogo. O Python permitiu abrir 18.448 arquivos,
comparar candidatos, testar hipóteses de offset e corrigir parsers em minutos,
com a instalação real como entrada somente leitura. Esse código é o **oráculo**
de engenharia reversa: ele continua sendo a referência para validar o port e a
ferramenta para investigar formatos novos.

O port em si não pode ser Python: o alvo é um runtime nativo, com loop de
jogo, renderer, física, streaming e integração com as bibliotecas do jogo. A
linguagem escolhida é **C++20**, não C, porque o runtime vai precisar de
`std::span`, containers, RAII, tratamento de erros e, mais adiante, integração
com SDL/Vulkan/PhysX e com os formatos já mapeados. C continuaria possível,
mas exigiria reimplementar manualmente estruturas que o C++ oferece com
segurança de tipos.

A troca acontece por camada, não de uma vez. O critério é: **o formato está
estável e validado contra a instalação**. A primeira camada é a de containers,
porque todo o resto (índice de recursos, área, colisão) depende dela.

O Python não será embutido no runtime. Ele permanece como:

- ferramenta de engenharia reversa e inspeção;
- oráculo para comparar bytes, contagens e nomes;
- gerador de fixtures sintéticas para os testes nativos.

## Escopo desta fase

`native/src/content/container.cpp` lê apenas cabeçalho e tabela de entradas:

- assinatura `ERF V2.0` em ASCII ou UTF-16LE (a instalação real usa UTF-16LE);
- V2.0: início `0x20`, entrada de 72 bytes, nome de 64 bytes UTF-16LE;
- V2.1: início `0x20`, entrada de 44 bytes, nome de 32 bytes ASCII;
- V2.2: início `0x38`, entrada de 76 bytes, nome de 64 bytes UTF-16LE,
  `flags`, `module_id` e digest de 16 bytes;
- contagem de entradas em `0x10`, limite configurável de 100.000;
- nomes decodificados para UTF-8, cortados no NUL e aparados;
- nenhum payload é lido, extraído ou descriptografado.

O leitor rejeita tabela que ultrapasse o tamanho do arquivo, contagem acima do
limite e cabeçalho menor que 32 bytes. Uma assinatura `ERF` com versão
desconhecida é marcada como reconhecida mas não suportada, em vez de falhar.

## API

```cpp
namespace dao::content {

struct ContainerEntry {
  std::string name;
  std::uint32_t offset;
  std::uint32_t stored_bytes;
  std::optional<std::uint32_t> unpacked_bytes;
};

struct Container {
  std::string source;
  std::uint64_t file_size;
  std::string signature;
  ContainerVersion version;
  bool recognized;
  bool supported;
  std::uint32_t entry_count;
  std::uint16_t entry_size;
  std::uint64_t table_end;
  std::vector<ContainerEntry> entries;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> module_id;
  std::string password_digest_hex;
};

Container parse_container(std::span<const std::byte> data, ...);
Container read_container(const std::filesystem::path& path, ...);

}
```

`parse_container` trabalha sobre bytes em memória e é o que os testes usam.
`read_container` lê só o prefixo necessário do arquivo e nunca carrega o
payload.

## Build e testes

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

Os testes nativos montam containers sintéticos em memória para V2.0, V2.1 e
V2.2 e cobrem assinatura UTF-16LE, assinatura ASCII, nomes aparados, limite de
entradas, tabela além do arquivo e leitura do disco.

## Validação contra a instalação

O scanner nativo percorre a instalação e lê apenas cabeçalhos e tabelas:

```bash
native/build/dao-container-scan "<root>" --json
```

Resultado na instalação de referência, idêntico ao do Python:

```text
arquivos                 10.506
reconhecidos             10.506
suportados               10.506
V2.0                     10.142 arquivos   263.011 entradas
V2.1                         18 arquivos       730 entradas
V2.2                        346 arquivos    45.926 entradas
entradas totais         309.667
erros                         0
tempo                     0,65 s
```

Além das contagens, os nomes, offsets, tamanhos armazenados e tamanhos
descompactados foram comparados linha a linha com o Python em amostras das
três versões (V2.0, V2.1 e V2.2), sem diferenças.

## Próximo

1. Portar o leitor GFF V3.2 (`ARE`) para C++, comparando com `gff3.py` e com
   os 71.706 objetos já lidos.
2. Portar o leitor GFF V4.0 (`ARL`/`RML`/`PHY`) e o `.opf`/`.phy`.
3. Implementar o índice de recursos e a resolução por camada/`Priority`/idioma
   em C++.
4. Só então montar o carregador de área nativo e, depois, o renderer.
