# Fase 31 — Arquitetura de renderização (hardware moderno)

## Estado atual (honesto)

- O runtime é C++20 headless; o desenho existe **apenas** como ferramenta de
  validação (`native/tools/dao-view.cpp`), com rasterizador por software
  (z-buffer em CPU, culling simples).
- Não há camada de render no runtime, nem backend de GPU. SDL é usado só para
  janela/entrada no modo interativo.
- Consequência: hoje nada usa GPU, threads de desenho, instancing ou streaming.
  Isso é aceitável para validação determinística, **não** para o jogo.

## Princípio

O rasterizador por software fica como **referência determinística** (golden
images, testes de imagem sem GPU). O caminho de execução é um backend Vulkan.
Nada no formato lido deve ditar o desenho: geometria, skinning, materiais e
culling são dados; o backend decide como submetê-los.

## Camada a criar: `dao::render`

```
NativeFrame            // swapchain/frame context, fences, image index
RenderDevice           // backend (vulkan | software)
PipelineKey            // material + vertex layout + blend/depth state
MeshHandle             // vertex/index buffers residentes (mmh/msh decodificados)
SkinningBuffer         // palette por instância (bone matrices) por frame
DrawList               // itens prontos: mesh, material, matriz, palette
RenderTarget           // offscreen RGBA16F/8 ou swapchain
```

Regras:
- `DrawList` é montada pela cena (área/cutscene) sem conhecer a API gráfica.
- `SkinningBuffer` sobe paletas por instância; skinning acontece na GPU
  (compute ou vertex shader), nunca no CPU por frame.
- `MeshHandle` é imutável e compartilhado: uma malha sobe uma vez por área.
- `PipelineKey` agrupa por material/estado; o backend ordena e instancia.

## Contorno moderno

- **Frames em voo**: 2–3 frames em paralelo, `vkWaitForFences` em vez de
  `vkDeviceWaitIdle` (hoje o viewer serializa tudo).
- **Instancing**: um `vkCmdDrawIndexed` por (mesh, material) com
  `instanceCount` = número de atores; o cutscene com 7 atores não deve gerar
  7 binds.
- **GPU skinning**: paleta em storage buffer; 4 pesos/vértice já vêm do `.msh`.
- **Culling**: frustum por submesh (AABB do `.mmh`), não por ator.
- **LOD**: ~~`_ll`/`_lowlod`~~ — corrigido na fase 28: não há pares
  `X`/`X_ll`, então esses nomes não são níveis de LOD. Troca de LOD precisa de
  outra fonte (provavelmente dados de área/streaming), ainda não encontrada.
- **Assincronia**: carregar/parsear `.mmh`/`.msh`/`.dds`/`.mao` em pool de
  threads e subir buffers com staging; nada de decodificar no frame.
- **Streaming por área**: `RoomLayout`/`AreaLayout` já dão o grafo de salas;
  carregar por sala visível, liberar por ociosidade.
- **Texturas**: transcodificar DDS → BCn nativo (BC1/BC3 já é o formato de
  GPU); sem decode para RGBA na CPU em produção.
- **Formato de destino**: HDR (RGBA16F) + tonemap; o original é LDR, mas o
  pipeline moderno não deve ser travado nele.

## Ordem de implementação

1. `dao::render` com interface + backend **software** (feito): `render.hpp` +
   `SoftwareBackend` com z-buffer, interpolação perspectiva-correta, luz por
   vértice, `ML` repeat de UV e teste de determinismo. O `dao-view` **já desenha
   por esse backend** (offscreen e janela) e o rasterizador próprio foi
   removido; paridade medida contra o rasterizador antigo: diferença média de
   0,01 e 0,00 por canal em `plc_dwarfcrown` e no corpo montado da Leliana.
2. Backend **Vulkan** (feito, headless offscreen): instância/dispositivo,
   render pass com cor RGBA8 + depth32, pipeline com push constants
   (transform/cor/flags 96 B) e UBO (normais), texturas via staging →
   `SHADER_READ_ONLY_OPTIMAL`, readback por buffer host-visível. Viewport com
   altura negativa para casar a orientação do backend por software.
   Profundidade codificada como `z/w = 1 - near/w`: sem isso o z de clip
   ficava constante e o teste de profundidade descartava quase todo
   fragmento (peças "não renderizadas"). Paridade: cena sintética **0**;
   corpo montado da Leliana **0,065/255** de média, com cobertura idêntica
   (67.240 vs 67.237 pixels).
   `dao-view --backend vulkan` usa o caminho novo. Malhas ficam residentes por
   `MeshData*` e as normais usam UBO dinâmico com um slot por draw; a cena é
   convertida uma vez (`PreparedScene`) em vez de por quadro.
   Skinning em GPU entregue nos dois backends: `Vertex` ganhou 4 índices +
   4 pesos, o software faz o blend na CPU (espelho) e o Vulkan recebe a paleta
   por storage buffer dinâmico (`set=2`); `flags.z` liga o caminho. Paridade
   software×Vulkan num caso de 1 osso: **0** de diferença.
   `dao-view --gpu-skin` usa a paleta real (`skin_matrices`) com os índices de
   blend mapeados pelo palette por submesh: o galo animado sai **idêntico** ao
   caminho de deformação em CPU (0 pixels de diferença, média 0,000) e, no
   Vulkan, 0 pixels faltando / 1 extra e média 0,077. Dois detalhes que eram
   obrigatórios: o blend **não** renormaliza (o `deform` de referência acumula
   os pesos) e a câmera precisa enquadrar o AABB da pose deformada, não o bind.
   Custo neste modelo pequeno (806 vértices): CPU 1,44 ms/quadro contra 4,9 ms
   no Vulkan — o readback offscreen domina; a vantagem aparece com muitos
   atores e malhas grandes.
   Custo medido (640×800, 2 draws, 7.322 triângulos): gravação **0,42 ms**,
   `begin_frame` ~1 ms, e **10,6 ms** de `resolve` — dominado pelo readback de
   2 MB + fence do modo offscreen, que o caminho de tela não paga. O backend
   por software leva 6,8 ms para o quadro inteiro; ou seja, o desenho em GPU já
   é ~16× mais barato que o rasterizador, e o custo visível é a captura.
3. **Instancing** (feito): `Backend::draw_instanced` recebe `Instance`
   (matriz de modelo + paleta própria) e o Vulkan faz **um** `vkCmdDrawIndexed`
   com `instanceCount`; transform e base de paleta vão como atributos por
   instância e cada instância indexa sua faixa no storage buffer de ossos.
   Paridade instanciada software×Vulkan: **0** de diferença (2 instâncias com
   paletas distintas, 12.288 pixels cobertos). 64 galos animados: 4,6 ms/quadro
   (dominated pelo readback).
   **Enquadramento por conjunto**: a câmera passa a considerar a fileira de
   instâncias (`distance >= focal * (spread + modelo) * 1,6 / largura`) — com 64
   galos, **64 desenhados e 0 descartados**.
   **Culling** no draw list: AABB por submesh (espaço bind) testado contra o
   volume de clip, e o mesmo teste por instância depois de aplicar a matriz do
   modelo. Com 64 galos pedidos, **19 desenhados e 45 descartados**
   (`DAO_VIEW_STATS=1`), sem mudança de imagem dentro do quadro.
4. ~~LOD por distância usando os `_ll`~~ (premissa inválida; ver fase 28).
5. Streaming por sala + job system para decode.

## Não-objetivos

- Reproduzir o pipeline de 2009 (nem o custo, nem as limitações).
- Trocar precisão/ordem de decodificação: validar contra o oráculo continua
  obrigatório; o que muda é só o caminho de desenho.
