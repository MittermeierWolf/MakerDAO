# Núcleo nativo — Fase 5: física (`.phy` e `.opf`)

## Escopo

Esta fase traz para o núcleo nativo a geometria de colisão do jogo: os `.phy`
(GFF4 `PHY V0.1`) guardados nos containers de modelo e os `.opf`
(`NxuStream2`) que descrevem a física estática dos ambientes. O resultado é
geometria em espaço de modelo/mundo pronta para o carregador de área, não um
renderer.

A instalação continua somente leitura: os payloads são lidos em memória, nunca
extraídos, e nenhum dado proprietário é distribuído.

## Componentes

- `native/include/dao/xml/xml.hpp` + `native/src/xml/xml.cpp`: parser XML
  mínimo (elementos, atributos, texto direto, entidades, comentários, CDATA e
  declarações). Evita uma dependência externa no runtime.
- `native/include/dao/physics/pose.hpp` + `pose.cpp`: pose 3x4 row-major,
  composição `outer * inner`, transformação de pontos (arredondada por
  `float`), matriz de rotação de quaternion `(x,y,z,w)` normalizado e
  `pose_from`.
- `native/include/dao/physics/phy_scene.hpp` + `phy_scene.cpp`: travessia do
  GFF4, shapes `shap` (`sphs`/`boxs`/`caps`/`mshs`), decodificação do blob
  PhysX `NXS`/`MESH` e localização de listas via `gff4::locate_list`.
- `native/include/dao/physics/opf_scene.hpp` + `opf_scene.cpp`: leitura do
  cabeçalho de dois `uint32`, do documento `<NXUSTREAM2>` e do bloco binário
  posterior; cena descritiva, colisão por ator e `TriangleSoup` de mundo.

## Formato

### `.phy`

- É GFF V4.0 tipo `PHY V0.1`; o nome do modelo vem do campo `6000`.
- Shapes são structs com `label_tag == "shap"`:
  `6058` kind (1 esfera, 2 caixa, 3 cápsula, 5 malha), `6059` nome,
  `6060` quaternion, `6061` posição, `6240` parâmetro.
- `mshs` embute um blob `NXS\x01` + `MESH`: flags em `+12`, escala em `+16`,
  contagens em `+28`/`+32`, vértices em `+36` (12 bytes cada) e índices em
  seguida. A largura do índice é `u8` se `vertex_count <= 0x100`, `u16` se
  `<= 0x10000`, senão `u32`.
- `6076` é escala de build do PhysX e `6240` não é escala geométrica; nenhum
  dos dois é aplicado aos vértices.
- Nem todo `.phy` tem geometria: 4.532 de 10.838 têm shapes; ausência de
  shapes é um caso válido.

### `.opf`

- Dois `uint32` LE no início: tamanho total declarado (deve igualar o tamanho
  do arquivo) e tamanho do XML. O XML começa em `<NXUSTREAM2>` e termina em
  `</NXUSTREAM2>`; o bloco binário "cooked" posterior não é XML.
- `NxuPhysicsCollection` traz `id`, `sdkVersion` e `nxuVersion`.
- `NxTriangleMeshDesc` contém `NxSimpleTriangleMesh` com `points` e
  `triangles`; `NxActorDesc` traz `globalPose` e shapes
  (`NxBoxShapeDesc`, `NxCapsuleShapeDesc`, `NxSphereShapeDesc`,
  `NxTriangleMeshShapeDesc`, ...). `group` é um elemento filho de
  `NxShapeDesc`, não um atributo.
- A pose de mundo de cada shape é `globalPose ∘ localPose`.
- Dimensões de primitivas passam por `float` (o oráculo Python usa
  `array('f')`), o que é necessário para casar o digest de colisão.

## API

```cpp
namespace dao::physics {

using Pose = std::array<double, 12>;
Pose compose(const Pose& outer, const Pose& inner);
std::vector<float> transform_points(std::span<const float> points, const Pose& pose);
std::array<double, 9> quaternion_matrix(const std::array<double, 4>* orientation);
Pose pose_from(const std::array<double, 3>* position,
               const std::array<double, 4>* orientation, double scale = 1.0);

struct PhyScene { std::string name; std::string entry; std::vector<PhyShape> shapes; };
PhyMesh parse_mesh_blob(std::span<const std::byte> blob);
PhyScene parse_phy(std::span<const std::byte> data, std::string entry = {});
PhyScene read_phy(const std::filesystem::path& path);
PhyScene read_phy_entry(const std::filesystem::path& container, std::string_view entry);

struct PhysicsScene { /* malhas e atores descritivos */ };
struct CollisionScene { /* malhas, atores, instâncias e primitivas */ };
struct TriangleSoup { /* vértices, índices, grupos e limites */ };
xml::Node parse_opf_document(std::span<const std::byte> data);
PhysicsScene parse_physics_scene(std::span<const std::byte> data, std::string source = {});
CollisionScene parse_collision_scene(std::span<const std::byte> data, std::string source = {},
                                     std::size_t max_triangles = kDefaultMaxTriangles);
TriangleSoup build_triangle_soup(const CollisionScene& scene,
                                 std::size_t max_triangles = kDefaultMaxTriangles);

}
```

## Ferramentas

```bash
native/build/dao-phy-scan "<root>" > phy_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_phy_scan.py "<root>" > phy_python.tsv
diff phy_native.tsv phy_python.tsv

native/build/dao-opf-scan "<root>" > opf_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_opf_scan.py "<root>" > opf_python.tsv
diff opf_native.tsv opf_python.tsv
```

Cada linha de `.phy` traz caminho, nome, contagem de shapes, malhas, vértices,
triângulos, contagem por tipo e um digest FNV-1a 64 que inclui vértices e
índices. Cada linha de `.opf` traz coleção, versões, malhas, atores, contagens
por tipo de shape, triângulos instanciados, limites do soup e digest.

## Validação contra a instalação

```text
.phy legíveis           19.451
.phy ignorados (V2.2)    2.359
erros                        0
shapes                  34.838
malhas                   7.398
vértices             4.972.258
triângulos           8.555.202
tempo                   20,8 s
```

```text
.opf                     132
erros                      0
malhas                  9.176
vértices            1.464.248
triângulos          2.506.410
atores                 65.896
triângulos instanciados 2.506.410
tempo                    4,0 s
```

As saídas do C++ e do oráculo Python foram comparadas linha a linha e são
**idênticas** nos dois casos.

## Testes nativos

`native/tests/physics_tests.cpp` monta dados sintéticos e cobre:

- composição de poses, quaternion de 90°, transformação de pontos e escala;
- blobs `NXS`/`MESH` com índices `u8`, `u16` e `u32`, índice fora da faixa e
  blob truncado;
- XML com atributos, entidades, CDATA, elementos vazios e tag desbalanceada;
- um `.phy` sintético com struct, lista de structs, string UTF-16 e malha;
- um `.opf` sintético com malha, ator, caixa, `localPose`, `group` e soup de
  mundo.

Suíte completa: **160 testes Python + suíte nativa** (5 executáveis: container,
GFF3, GFF4, valores GFF4 e física).

## Próximo

1. Portar `room_layout.py` (`RML`) e o carregador de área.
2. Implementar o índice e a resolução de recursos em C++.
3. Montar o carregador de área nativo sobre containers, GFF3, GFF4 e física.
