# Núcleo nativo — Fase 6: room layout (`RML`)

## Escopo

Cada ambiente guarda um `.rml` por sala dentro do RIM principal. Um `RML` é
GFF V4.0 tipo `RML V4.0` e descreve a posição/orientação da sala, os modelos
instanciados, o fog e os protótipos de scatter. Esta fase porta
`room_layout.py` para o núcleo nativo, sem decodificar instâncias de scatter ou
colocações de árvores.

O leitor lê o payload em memória e nunca escreve na instalação.

## Formato

### Sala (`ROOM`)

- `4` posição (`vector3f`), `5` orientação (`quaternionf`).
- `3050` lista de structs `MDL` com os modelos.
- `3165` cor do fog (`vector3f`), `3166` distância máxima, `3167` intensidade
  máxima, `3168` habilitado (`sint8`), `3169` distância mínima.
- `3373` `scatter_prototype` e `3374` `scatter_msi_data` (strings).

### Modelo (`MDL`)

- `4` posição, `5` orientação, `3059` escala.
- `3061` id, `3062` nome, `3063` arquivo.
- `3320` `instance_id`, `3321` centro dos bounds, `3322` raio dos bounds.
- `3504` animação padrão, `3505` blend tree.

Strings são sempre indiretas (o campo guarda um `u32` relativo a uma string
UTF-16 com prefixo de tamanho) e o leitor remove `\0` à direita, como o
oráculo. `include` limita apenas os campos de topo, então os modelos mantêm
todos os seus campos.

## API

```cpp
namespace dao::world {

struct RoomModel {
  std::optional<std::int64_t> model_id;
  std::string name;
  std::string file;
  std::optional<double> scale;
  std::optional<std::array<double, 3>> position;
  std::optional<std::array<double, 4>> orientation;
  std::optional<std::array<double, 3>> bounds_center;
  std::optional<double> bounds_radius;
  std::string instance_id;
  std::string default_animation;
  std::string blend_tree;
};

struct FogInfo {
  std::optional<bool> enabled;
  std::optional<std::array<double, 3>> color;
  std::optional<double> min_distance;
  std::optional<double> max_distance;
  std::optional<double> max_intensity;
};

struct RoomLayout {
  std::string container;
  std::string entry;
  std::optional<std::array<double, 3>> position;
  std::optional<std::array<double, 4>> orientation;
  std::vector<RoomModel> models;
  FogInfo fog;
  std::string scatter_prototype;
  std::string scatter_msi_data;
};

std::vector<std::string> list_room_layouts(const std::filesystem::path& container);
RoomLayout parse_room_layout(std::span<const std::byte> data, std::string entry = {});
RoomLayout read_room_layout(const std::filesystem::path& container,
                            std::string_view entry);

}
```

## Ferramentas

```bash
native/build/dao-rml-scan "<root>" > rml_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_rml_scan.py "<root>" > rml_python.tsv
diff rml_native.tsv rml_python.tsv
```

Cada linha traz caminho do container + entrada, número de modelos, estado do
fog, posição/orientação da sala e um digest FNV-1a 64 de todo o layout,
incluindo fog, scatter e cada campo de cada modelo.

## Validação contra a instalação

```text
containers                 216
arquivos .rml            9.870
modelos                226.710
erros                        0
tempo                    1,4 s
```

Todos os `.rml` são de containers V2.0; não há `.rml` solto na instalação.
A saída do C++ e do oráculo Python foi comparada linha a linha nos 9.870
layouts e é **idêntica**.

## Testes nativos

`native/tests/room_layout_tests.cpp` monta um `RML V4.0` sintético e cobre:

- posição/orientação da sala, fog e strings de scatter;
- um modelo em lista inline de structs com id, nome, arquivo, escala, posição,
  orientação, bounds, instância, animação e blend tree;
- lista de modelos vazia;
- rejeição de um payload que não é `RML `.

Suíte completa: **160 testes Python + suíte nativa** (6 executáveis: container,
GFF3, GFF4, valores GFF4, física e room layout).

## Próximo

1. Portar o carregador de área, ligando `ARL`/`RML` a `.phy`/`.opf`.
2. Implementar o índice e a resolução de recursos em C++.
3. Montar o carregador de área nativo sobre containers, GFF3, GFF4, física e
   room layout.
