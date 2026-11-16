# Fase 1 — Identidade e análise inicial do executável

Data da análise: 2026-11-16

## Artefato

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/bin_ship/DAOrigins.exe
```

Identidade observada:

| Campo | Valor |
|---|---|
| SHA-256 | `400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd` |
| Formato | PE32 |
| Arquitetura | x86 / 32-bit |
| Tamanho | 10.594.144 bytes |
| Image base | `0x00400000` |
| Entry point RVA | `0x009ED2EE` |
| Entry point virtual | `0x00DED2EE` |
| Seções observadas | 8 no carregamento Ghidra |

O timestamp PE é de 2 de novembro de 2011. Ele não comprova sozinho que a
build é a v1.05; essa confirmação ainda deverá ser feita com os arquivos de
patch e metadados da instalação.

## Ambiente

| Componente | Versão/localização |
|---|---|
| REA | 6.9.0 |
| Provedor | Ghidra 12.2 |
| Java | Eclipse Temurin 25.0.5, 64-bit |
| Host | Linux x86_64 |

O Ghidra foi obtido do release oficial e verificado pelo SHA-256 publicado:

```text
2c2cd776db3c1f6a097ba418922378ac3649cadd5e844a6f5f088ae628a7be67
```

O JDK foi verificado pelo SHA-256 do pacote Temurin usado:

```text
68982529869257d0ee6b824ec5aa270ff8b118bb438670da0b97ebdab178d7fb
```

## Inventário Ghidra/REA

O auto-analysis terminou e a REA reportou:

- 538 procedimentos no inventário do provedor;
- 11.530 strings definidas pelo Ghidra;
- segmentos `Headers`, `.text`, `.rdata`, `.data`, `.tls`, `.rsrc`, `.reloc`
  e `.bind`;
- image base observada: `0x00400000`;
- referência a `DragonAge.pdb`, GUID
  `c71bab02-eb89-4dab-9cc4-8bd397ffd23e`, age `1`, com estado de carga
  desconhecido.

O inventário de procedimentos não deve ser interpretado como prova de que
todos os procedimentos existentes foram descobertos. A própria REA classifica
a cobertura de descoberta como desconhecida.

## Entry point

O endereço `0x00DED2EE` foi localizado pela busca do procedimento Ghidra
`entry`. A análise retornou:

- 247 basic blocks;
- 6.107 bytes de corpo em oito intervalos não contíguos;
- 1 caller observado;
- 3 callees resolvidos:
  - `0x00DED005` — `FUN_00ded005`;
  - `0x00DED201` — `FUN_00ded201`;
  - `0x00DED267` — `FUN_00ded267`;
- 66 chamadas sem destino resolvido;
- 1.025 referências de saída observadas;
- pseudocódigo disponível, mas não equivalente ao código-fonte original.

### Interpretação inicial

O entry point não aparenta ser diretamente o loop principal do jogo. O
pseudocódigo decompilado mostra características de um bootstrap/loader:

- cópia e transformação de dados embutidos;
- validações internas;
- alocação de memória executável;
- validação da assinatura `MZ`/`PE` de uma imagem carregada;
- cópia das seções da imagem;
- aplicação de relocations;
- resolução de imports;
- seleção de uma função de inicialização indireta;
- criação de estado compartilhado e sinalização de erro.

Essa interpretação é uma inferência baseada no pseudocódigo e nas chamadas
observadas. Ainda não é uma identificação definitiva do módulo de gameplay.

O próximo alvo deve ser determinar qual endereço é chamado pelo loader depois
da preparação da imagem e correlacioná-lo com os módulos exportados e com o
carregamento de recursos.

## Subsystems confirmed by string/import evidence

The first string pass confirms integration surfaces for:

- Direct3D 9, including `Direct3DCreate9`;
- FMOD event/audio runtime, including version checks, event groups, callbacks,
  3D attributes and memory statistics;
- PhysX through `PhysXLoader.dll`;
- SpeedTree runtime, including geometry, wind, LOD and collision interfaces;
- Umbra, including camera, cells, visibility resolution and occlusion queries;
- Dragon Age engine services such as `WorkerThread`, `FileIO`, `Streaming`,
  `Render` and `Update`;
- GUI messages for inventory, journal, character generation, crafting,
  containers, quests, codex and stores;
- `DragonAge.ini`, talk tables, voice language and add-in XML configuration.

This establishes integration surfaces, not runtime call order. A string or
import match alone does not prove that a subsystem is initialized on every
execution path.

## Subfunções do bootstrap

As três subfunções resolvidas diretamente pelo entry point foram analisadas:

| Endereço | Nome Ghidra | Tamanho aproximado do pseudocódigo | Basic blocks | Observação |
|---|---|---:|---:|---|
| `0x00DED005` | `FUN_00ded005` | 2.796 unidades | 41 | rotina auxiliar com fluxo interno resolvido |
| `0x00DED201` | `FUN_00ded201` | 419 unidades | 5 | rotina auxiliar curta |
| `0x00DED267` | `FUN_00ded267` | 468 unidades | 12 | rotina auxiliar curta |

Os nomes acima são nomes automáticos do Ghidra, não nomes originais.

## Evidências REA

As evidências permanecem na sessão REA atual:

- overview: `ev_85a7d6edb555a322b44281d59a43fbb1cf9e1f8a4f2d1e1d02fc7b87e28ceb5b`
- busca do entry point: `ev_3b5447f107a7ac847f3d5854e8fe46d8fa9e4f3382d46a05ea234a08d100b254`
- análise do entry point: `ev_009edd462f7f667236e9bb972ae16dcf2fb67d2c705cf7b2befc214beb71261f`
- callees do entry point: `ev_ea9082f0832cec07e9f9a2308be76348259046cf0d647266152ccff345351cfc`

As evidências completas não são armazenadas no Git para evitar colocar
pseudocódigo ou dados derivados do executável proprietário no repositório.

## Limitações e próximos alvos

Ainda não foi possível afirmar:

- qual função corresponde ao `main` lógico da engine;
- qual módulo contém o ciclo principal;
- quais funções inicializam Direct3D, FMOD, PhysX, SpeedTree, Umbra e Bink;
- quais rotinas implementam o sistema de recursos;
- onde estão os alocadores e caches de longa duração;
- se o PDB correspondente está disponível e pode ser usado legalmente;
- quais partes da lógica estão em DLLs externas.

Próxima investigação recomendada:

1. seguir os destinos indiretos e a imagem carregada pelo bootstrap;
2. mapear as funções que referenciam as imports de Direct3D, FMOD e PhysX;
3. analisar os exports `GThread`, `GSysFile`, `GBufferedFile`, `GImage`,
   `GMatrix2D` e `GColor`;
4. buscar strings relacionadas a configuração, recursos, módulos, saves e
   inicialização;
5. produzir um mapa de subsistemas antes de escrever o runtime do port.

String-search Evidence IDs for this pass:

- Direct3D 9: `ev_d5bd744ac506bc776fcd1a03f7b75271788e8cc82240983896269d170e298379`
- FMOD: `ev_67c7063ce5cde4c1d8dc75098ce8fd4d7340481ee0811d093345f3bb2ce0d4ff`
- PhysX: `ev_7eca8fed8cd48b7cd877142217ab5f12fd18a680590e6ca60136c8539c623290`
- SpeedTree: `ev_a165436148f9a05f307c0a26e3f8adef51cef3579ffbd6c69848bc16816d7b12`
- Umbra: `ev_31cc39d32cb04a73ba7b9d63818e4e93640e9c9098c4b040186cb9ebf26b1afe`
- Dragon Age engine/GUI: `ev_7f95d71ac25d1bb4552864c290e40217ebbb37e63608525d890b930a4ef44551`
