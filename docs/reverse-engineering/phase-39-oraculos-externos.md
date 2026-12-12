# Fase 39 — Oráculos externos (DAODecomp, xoreos, nwnxee, fnv_decomp)

Análise feita em 2026-12-12 sobre quatro projetos externos baixados em
`/home/mittermeier/development/dragonagedecomp/` (fora do repositório, não versionado).
Este documento fixa **o que pode ser usado**, **o que não pode**, e **o que isso muda
no plano**.

## Regra de uso (vale para os quatro)

| Projeto | Licença | O que é | O que podemos tirar |
|---|---|---|---|
| DAODecomp | GPLv3 | Decompilação byte-a-byte de `DAOrigins.exe` (GOG 1.05.13263.0, VC8) | **Fatos**: nomes de classes, schemas de formato, ids de campo, tabelas de opcode, semânticas. Nunca código. |
| xoreos | GPLv3 | Reimplementação da Aurora (KotOR → DA:O) | **Fatos** de formato e semântica de motor. Nunca código. |
| nwnxee/unified | GPLv3 | Extensor de servidor (NWN:EE) com headers RE da Aurora | **Fatos** de modelo de objetos, script, área. Nunca código. |
| fnv_decomp | CC0 | Decompilação do Fallout: New Vegas | **Estratégia** de projeto/verificação (domínio público, pode ser adaptada). |

Continua valendo a regra do projeto (`AGENTS.md`): código derivado do executável
original fica estritamente separado da nossa implementação. Aqui isso significa:
**ler para obter fatos, reimplementar do zero, verificar contra o nosso próprio
install**. Um id de campo ou um nome de enum é fato; uma função copiada não é.

## DAODecomp — o que ele é

- 684.257 linhas; 785 unidades de tradução `.cpp`; 2.205 headers canônicos.
- Alvo: `DAOrigins.exe` GOG `1.05.13263.0`, MSVC 8 (2005 SP1).
- Cada função traz o endereço original (`// FUNCTION: 0x00A2DC10`) e o TU de origem.
- Cobertura por subsistema (nº de `.cpp`): Rendering 145, ThirdParty_Scaleform 113,
  GUI 65, Game 55, Core 50, Resources 41, ThirdParty_FaceFX 36, Animation 31,
  World 29, Physics 27, AI 23, App 18, GameModes 13, Scripting 10, Data 10.

É o **oráculo de especificação** que faltava: o jogo original com nomes reais, e um
mapa do que cada subsistema faz. Serve para responder "existe campo para isso?" antes
de qualquer heurística — exatamente o tipo de pergunta que já custou tempo aqui
(`--interior` por nome, `_ll` como LOD, `10050` como cabeça).

### Achado 1 — `.phy` é GFF4 (desbloqueia a física)

O item "physics mesh vertex array / index format undecoded" estava errado na
premissa: o `.phy` **não é um blob opaco**, é um GFF4 (`GFF ` V4.0) com árvore de
nós, cada nó com formas de colisão. Schema lido de `src/Physics/PHYLoader.cpp`
(`ReadPHYRoot`, `ReadPHYNode`, `ReadPHYShape`, `ReadPhyCookedData`):

| Label | Dec | Conteúdo |
|---|---|---|
| `0x1770` | 6000 | nome do objeto (o `.mmh` dono, ex. `c_berkbeara_0.mmh`) |
| `0x185d` | 6237 | volume do objeto (float) |
| `0x1b57` | 6999 | filhos (struct indexada: nós e `cobj`) |
| `0x1770` | 6000 | nome do nó (`SpineControl`, `Spine05`, …) |
| `0x17aa` | 6058 | **tipo da forma**: 1 esfera, 2 caixa, 3 cápsula, 4 malha cozida, 5 heightfield |
| `0x17ab` | 6059 | nome do material físico |
| `0x17ac` | 6060 | rotação (quaternion, default 0,0,0,1) |
| `0x17ad` | 6061 | posição (vetor4, w=1) |
| `0x17af`–`0x17b6`, `0x1885`, `0x1897`, `0x18a1` | 6063–6070, 6277, 6295, 6305 | bits de máscara de colisão (byte cada) |
| `0x1860` | 6240 | volume da forma (float) |
| `0x1861` | 6241 | nome da forma (`CollisionBox03`) |
| `0x1864` | 6244 | permite spawn de emissor (byte) |
| `0x1865` | 6245 | grupo de colisão (default `0x1f`) |
| `0x186c` | 6252 | fadeable (byte) |
| `0x1b56` | 6998 | sub-struct por tipo |
| `0x17b7` | 6071 | dimensões da caixa (vec3) |
| `0x17b8` | 6072 | raio (esfera/cápsula) |
| `0x17b9` | 6073 | altura (cápsula) |
| `0x17bb` / `0x17bc` | 6075 / 6076 | eixo e extensão do heightfield |
| `0x17bd` | 6077 | **malha cozida**: lista → `u32 count` + payload PhysX 2.8.1 |

Labels `0x65646f6e` (`node`/`mshh`), `0x6a626f63` (`cobj`) marcam o tipo de filho.

**Verificado no nosso install** (`packages/core/data/abilities/bearform.rim`,
`c_berkbeara_0.phy`, 8.220 bytes): `GFF ` presente, topo com `0x1770`
(`c_berkbeara_0.mmh`) e `0x1b57`; descendo: `SpineControl` → `Spine05` →
forma tipo `2` (`0x17aa`) com `0x1861` = `CollisionBox03`, `0x1860` = 0,0897,
`0x1864` = 1, máscaras em `0x17b1..0x17b6`. O schema fecha.

Observação: os 19.090 `.phy` do install incluem cópias em `Addins/...` cujo
payload é protegido (`e3 d2 2f 9a …`) — são DLC V2.2, seguem opacos.

### Achado 2 — VM de scripts (opcodes)

`include/Scripting/VMOpcodes.h` dá a tabela completa: NWScript clássico `0x01`–`0x2D`
mais extensões de DAO:

| Opcode | Nome | Observação |
|---|---|---|
| `0x2E` | WaitFor | espera corrotina (segundos) |
| `0x2F` | WaitUntil | espera por delay |
| `0x30`–`0x33` | WriteArray / WriteArrayBP / ReadArray / ReadArrayBP | arrays |
| `0x34` | StoreStateAll2 | duplicata de StoreStateAll |
| `0x35` | Stop | halt / retorna Success |
| `0x36` | SetWaitTimeout | timeout em ms |
| `0x37` / `0x39` | GetRef / GetRefArray | referências (não tratadas no chunk) |

Comentários trazem detalhes que um teste de conformidade não dá: `SHRIGHTII` arredonda
negativos para zero (`neg; sar; neg`, `0x00A312BB`) e `USHRIGHTII` usa `sar` **com
sinal** (`0x00A3131C`), não `shr`. O cabeçalho do recurso é `NCS Vx.y` (versão lida de
`data[5]`/`data[7]`; `data[8] == 'B'` para variante binária).

### Achado 3 — semânticas de material do engine

`src/Rendering/MaterialSemantic.cpp` lista as classificações que o engine usa:
`opaque`, `punchthrough`, `transparent`, `additive`, `hair`, `MultipassHair`,
`LowLOD`, `static0..static3`, `terrain`, `cloth`, `distortion`,
`distortion_diffuse`, `emitter`, `emittersplat`, `emittergroup`, `occluder`,
`shadowreceiver`, `speedtree`, `character`, `face`, `prop`, `primitive`,
`closeup`, `debug`, `tooloverlay`, `StaticBlendFlat`.

Isso resolve por regra o que aqui foi resolvido por heurística de nome:

- **alpha test** = semântica `punchthrough` (e `hair`), não "tem alpha no nome".
- **transparência** = `transparent`/`additive`, não alpha do DDS.
- **duas faces**: `hair`/`MultipassHair` desenham em múltiplos passes — o "strand
  layer nunca desenhado" é um passe extra, não um submesh perdido.
- **LOD** = `LowLOD` declarado, reforçando que o sufixo `_ll` do nome não é a regra.

### Achado 4 — arquitetura de gameplay

`src/GameModes/`: `GameModeExplore` (andar pelo mapa), `GameModeCharGen`,
`GameModeDialog`, `GameModeCutscene`, `GameModeLoading`, `GameModePartyPicker`,
`GameModeMovie`, `GameModeGUI`, `GameModePregame`. É o esqueleto do "personagem
controlável": estado de modo + entrada + câmera por modo. `src/Data/` traz
atributos e smart objects (`SmartObject`, `Attribute`, `TokenStringReplacer`).

### Como consultar sem copiar

1. Buscar o subsistema (`grep -rn "<termo>" src/<Sub>`) e ler **a assinatura e os
   comentários**, não o corpo.
2. Extrair o fato: id de campo, constante, ordem de leitura, enum.
3. Escrever o nosso leitor do zero (Python oracle + C++), com digest FNV-1a64.
4. Validar contra o install — o repo é de GOG `1.05.13263.0`; o nosso é Steam, e
   qualquer divergência de versão aparece no sweep, não na leitura de um arquivo.

## xoreos

(a preencher — análise em curso)

## nwnxee/unified

(a preencher — análise em curso)

## fnv_decomp (estratégia)

(a preencher — análise em curso)

## O que muda no plano

1. **Física deixa de ser bloqueio.** `.phy` vira leitor (GFF4 + formas + payload
   PhysX por forma, tipo 4). Isso habilita colisão real (chão, degraus, paredes) e
   tira o modo `walk` da dependência exclusiva do grid de navegação.
2. **Materiais passam a ser por semântica.** Ler a semântica do `.mao` e aplicar
   `punchthrough`/`hair`/`transparent`/`LowLOD` como regras do engine, substituindo
   as heurísticas por nome (inclusive o filtro `--interior`).
3. **Culling por semântica**, não global: `opaque`/`punchthrough` de duas faces
   conforme o engine declara. É a correção certa para a cintilação de piso
   (faces internas de slabs empilhados) sem apagar o piso.
4. **Script VM entra no roadmap** com tabela de opcodes verificada, começando por
   `WaitFor`/`WaitUntil`/arrays (extensões DAO) que um VM de NWScript padrão não tem.
5. **Gameplay por modos** (`Explore` primeiro), em vez de um loop de câmera livre.
