# Núcleo nativo — Fase 19: primeira cena renderizada

## Escopo

Esta fase fecha o primeiro caminho renderizável de ponta a ponta: carregar um
modelo (`.mmh` + `.msh`), montar vértices e índices, resolver o material
(`.mao`) e a textura `.dds` e desenhar com um backend SDL2. O runtime
(`dao-runtime`) continua headless; a apresentação fica num binário separado,
`dao-view`, o único ligado contra SDL2.

Nenhum payload é modificado; os leitores só leem. A renderização em offscreen
(`--offscreen`) não exige display e serve como referência determinística.

## Novos leitores de formato

Três formatos entram em lockstep Python/C++ (oráculo em `src/dao_port/`,
núcleo em `native/`):

- `.mao` (material, XML): `MaterialObject` com `<Material Name>` (shader),
  `<DefaultSemantic Name>`, `<Texture Name ResName>` e parâmetros
  escalares/vetoriais. O leitor C++ ignora BOM UTF-8 (presente em
  `arial12.mao`), assim como o ElementTree do oráculo. `mml_tDiffuse` é o
  binding de textura usado pela cena.
- `.dds` (textura): cabeçalho DDS + decodificação do mip superior para RGBA8.
  Formatos observados na instalação: DXT1 (BC1), DXT3 (BC2), DXT5 (BC3) e
  descomprimido 16/32 bits (A4R4G4B4 e A8R8G8B8, lightmaps/atlas). A
  decodificação foi validada byte a byte contra o Pillow em DXT1, DXT5 e
  ARGB4444/8888.
- `.mmh` (hierarquia de modelo, `MMH V0.1`): topo `6000` (nome), `6005`
  (referência de malha) e `6256` (contagem de ossos); árvore genérica `6999`
  com nós `mshh` ligando sub-malha (`6000`) a material (`6001`, sem extensão)
  e palette de ossos (`6255`). Hierarquias vazias (LODs `_ll`/`_lc` sem malha
  própria) e referências de malha ausentes são puladas, não são erros.

## Montagem de geometria

`build_render_model` decodifica cada chunk da malha em vértices intercalados
(posição/normal/texcoord em float32) e índices, ligando cada chunk ao material
pelo nome (case-insensitive). A decodificação de elemento D3D cobre os tipos
observados (float3, float16_2/4) e os demais declarados (D3DCOLOR, ubyte4(n),
short2/4(n), ushort2n/4n, udec3, dec3n); a conversão half→float é a IEEE 754
exata, portanto os digests de vértice batem byte a byte com o oráculo.

O digest FNV-1a 64 cobre nome, referência de malha, sub-malhas, material,
vértices e índices montados.

## Renderizador `dao-view` (SDL2)

`native/tools/dao-view.cpp` carrega um modelo por base de nome, resolve
`.mmh`/`.msh`/`.mao`/`.dds` pelo índice de recursos, rasteriza com z-buffer em
software, projeção perspectiva, amostragem nearest-neighbour e luz frontal
(`0.25 + 0.75 · max(0, n·z)`), e grava BMP (`--offscreen`) ou abre uma janela
interativa (setas giram a câmera, ESC sai).

## Validação

- Suíte: 206 testes Python + 20 executáveis nativos (novos: `dds`, `material`,
  `model`), todos verdes.
- Comparadores `native/tools/compare_{dds,material,model}.py` (Python × C++,
  digests por `(container, entrada)`, pulando V2.2): 200 texturas, 300
  materiais e 200 modelos idênticos, 0 falhas.
- Cena real: `plc_dwarfcrown` (1 chunk, 2.830 vértices, 2.172 triângulos,
  material `Prop.mat`, difuso `pn_crown_01d.dds` DXT5 512×512) renderizada a
  BMP 512×512 com 85.364 pixels de modelo; `w_gax_ga01a_0` (916 vértices)
  também renderiza.
- Verificação headless de referência: `native/tests/data/plc_dwarfcrown_256.bmp`
  é a renderização de referência (256×256, 21.340 pixels de modelo); o script
  `native/tools/render_scene.py` re-renderiza o mesmo modelo em offscreen (sem
  janela/display) e compara byte a byte com a referência, saindo 0 somente em
  igualdade. A renderização é determinística.

## Arquivos

- `src/dao_port/{material,dds,model}.py`, `tests/test_{material,dds,model}.py`
- `native/include/dao/world/{material,model}.hpp`,
  `native/include/dao/render/dds.hpp`
- `native/src/world/{material,model}.cpp`, `native/src/render/dds.cpp`
- `native/tools/dao-{material,dds,model,view}.cpp`
- `native/tools/compare_{material,dds,model}.py`
