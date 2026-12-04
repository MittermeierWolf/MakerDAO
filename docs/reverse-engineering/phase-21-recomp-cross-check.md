# Fase 21 — Conferência cruzada com o recomp de Xbox 360

## Fonte

Build de recompilação estática do Dragon Age: Origins (Xbox 360) gerado localmente:

    ~/.local/share/DAORecomp/prefix/drive_c/users/steamuser/AppData/Local/DAORecomp-build/

Contém (a) o *runtime* e as ferramentas do projeto 96dot/Dragon-Age-Origins-Recomp
(MIT) em `DAORecomp/`, e (b) o código da engine regenerado a partir do `default.xex`
do disco em `ppc/` (255 MB) e `ppc_tu6/`. O código em `ppc/` é tradução
instrução-a-instrução (registradores `ctx.rN`), portanto ilegível para semântica de
alto nível; o valor prático está nos conversores legíveis de `DAORecomp/mods/convert/`
e nos cabeçalhos, que são uma **implementação independente dos mesmos formatos de PC**
que este port lê.

Licença: o *tooling* é MIT; o código gerado em `ppc/` deriva do executável da
BioWare/EA e **não** é MIT. Uso aqui é somente leitura, como oráculo de fatos; nada é
copiado para `src/`/`native/`. Fatos observados nesta fase:

## GFF V4.0 — confirmado (`DAORecomp/mods/convert/gff.h`)

Cabeçalho `"GFF V4.0"`, plataforma `"PC  "` (360 = `"X360"`), tipo de arquivo, versão
do tipo, contagem de structs, deslocamento dos dados. Templates de 16 bytes (fourcc,
contagem de campos, offset da tabela de campos, tamanho); campos de 12 bytes (label,
`type | flags << 16`, offset). Strings são comprimento + unidades UTF-16; referências e
listas são offsets a partir do `dataOffset` (listas começam com uma contagem); `-1` é
nulo.

Flags: `kList = 0x8000`, `kStruct = 0x4000`, `kRef = 0x2000`. Tipos:
`0..9` u8/i8/u16/i16/u32/i32/u64/i64/f32/f64, `10` vec3, `12` vec4, `13` quat,
`14` string, `15` color, `16` matrix, `17` tlk, `0xFFFF` generic. Quando `flags` tem
`kStruct`, o campo `type` é um **id de struct** (índice de template).

Tudo isso coincide com `src/dao_port/gff4.py` e `native/src/gff4/gff4.cpp`
(incluindo o `type` = id de struct e a indireção única de listas `0x2000` corrigida na
fase 18). Fato adicional (só importa para *escrever*): alinhamento de struct é 16 se
ele contém valores de 16 bytes (direta ou em structs inline), senão 4.

## Malhas `.msh` — confirmado (`DAORecomp/mods/convert/mesh.h`)

PC: posições e texcoords como float/half; normais, tangentes e pesos em half/float. A
versão 360 empacota normais/tangentes/pesos em `UB4N` ([-1,1]) e índices de osso em
`UB4`, e é big-endian. Como este port mira o PC, o decodificador de vértice
(`float16_2`/`float16_4`, `short4` para blend indices) está correto; os formatos
empacotados são só do 360.

## Esqueleto `.mmh` — confirmado (`DAORecomp/mods/convert/skeleton.cpp`)

Campos: `kName = 6000`, `kMeshName = 6005`, `kBoneIndex = 6254`, `kBonePalette = 6255`,
`kBoneCount = 6256`; `kNoBone = 0xFFFFFFFF` (no leitor Python/C++ isso é lido como
`-1` assinado). Nós são percorridos recursivamente por `fields` + `items`; a palette
(`6255`) é uma lista de índices de osso que os vértices indexam; o índice de osso do nó
(`6254`) e a palette referenciam o mesmo espaço de ossos. Isso valida a fase 20
(`read_skeleton`/`read_skin_data`) campo a campo.

Detalhe de hierarquia: o conversor usa, para remapear ossos entre rigs PC↔360, o
**ancestral que é osso mais próximo** (pula nós sem `6254`). Para compor a *bind pose*
isso não deve ser usado diretamente: nós sem osso (ex.: `GOB`, `GOD`) ainda têm
transformada (o `GOD` do `c_chicken` tem `rota` de 180°), então a transformada de mundo
de um osso compõe por todo o caminho da árvore. O leitor guarda o pai de árvore
imediatos (correto para composição); a etapa de deformação deve compor a árvore inteira
e só então indexar por osso.

Observação sobre ossos "sem nó": o conversor registra que ossos que o rig do console
omite permanecem como *nós de transformação sem índice*. O caso inverso — palette
referenciando um osso (ex.: dedos `4`/`8` do `c_chicken`) sem nó próprio — continua
uma observação em aberto para a deformação.

## Texturas `.dds` — confirmado (`DAORecomp/mods/convert/texture.h`)

DXT1/3/5 e BC5 (DXN) mantêm os blocos; A8R8G8B8, X8R8G8B8, A4R4G4B4 e L8 mantêm os
texels; outros formatos descomprimidos viram A8R8G8B8. Lê cabeçalho antigo e o DX10
(DXGI). O oráculo lê DXT1/3/5 + 16/32 bits descomprimidos e foi validado byte a byte
contra o Pillow. Amostra de 500 `.dds` da instalação: só `DXT1`, `DXT5` e os
descomprimidos; **nenhum com cabeçalho DX10**, então a ausência desse suporte não é
lacuna para o PC. Mapas de normal de PC são DXT5 com X no alpha (já registrado na
fase 9).

## Containers ERF — confirmado (`DAORecomp/ui/erf.h`)

Arquivos do jogo: ERF **V2.1** (`packages/*/data/*.erf`), nomes ASCII fixos de 32
bytes, dados zlib internos. Arquivos de PC: **V2.0** (mods e arquivos de script) e
**V2.2** (DLC do PC, possivelmente comprimido), com nomes UTF-16. Isso casa com o leitor
de containers deste port (V2.0/V2.1/V2.2) e com a classificação de V2.2 como DLC.

## Precedência de busca — `packages/core/data` vence `modules/<m>`

`DAORecomp/mods/game_files.cpp` monta o índice de nomes do jogo para o conversor de mods
e documenta a ordem:

    // The core's first: where a name is in both, it's read from there.
    std::vector<fs::path> folders = { gameRoot / "packages" / "core" / "data" };
    for (const auto& module : fs::directory_iterator(gameRoot / "modules", ec))
        folders.push_back(module.path() / "data");

e insere cada nome com `names_.emplace(Lower(name), archive)` — `emplace` **não**
sobrescreve uma chave existente, então a **primeira** ocorrência vence. Resultado: para
um nome presente em `packages/core/data` e em `modules/<módulo>/data`, vale o de
`packages/core/data`; entre módulos, vale a ordem de iteração do diretório.

Isto **corrobora** a inferência registrada em `PROJECT_STATE.md` (de que o indexador do
recompilado de 360 prefere `packages/core/data` a `modules/<módulo>/data`). É uma
implementação independente, do autor do recomp, com comentário afirmando espelhar o
comportamento do jogo; não é o código da engine em si. Não cobre a precedência entre
`packages/core/textures`, `Addins/*` e camadas/`Priority`, que seguem inferidas.

## O que este build NÃO responde

Semântica de nível de engine que depende da ordem de busca/montagem — precedência
completa entre containers, ordem de ativação de módulos/Addins, ordem de merge das talk
tables e escolha base/`_f`. A precedência core-vs-módulo foi corroborada (acima), mas o
resto está no código `ppc/` recompilado, que é instrução-a-instrução e sem nomes
(`sub_XXXXXXXX`), e o VFS do host (`DAORecomp/files.cpp`) só serve caminhos, não decide a
precedência. Confirmar as demais hipóteses exigiria observação em runtime (executar o
recomp e instrumentar) ou leitura do `ppc` — fora do escopo desta conferência estática.

## Conclusão

Os leitores de GFF4, malha, esqueleto/skinning e DDS deste port batem, casa a casa, com
uma implementação independente dos mesmos formatos. Nenhuma correção de leitor foi
necessária. As hipóteses de ordem de busca continuam em aberto e dependem de
observação em runtime.
