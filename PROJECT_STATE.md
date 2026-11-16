# Project State

## Objective

Construir uma reimplementação nativa e multiplataforma de Dragon Age:
Origins Ultimate Edition, inicialmente para Linux x86_64 e depois Windows
x86_64, usando a instalação legítima fornecida pelo usuário apenas como fonte
de referência e dados.

## Requirements

- Não distribuir executáveis, DLLs, assets, saves ou dumps proprietários.
- Não executar instaladores DLC como parte do port.
- Manter o código original separado da implementação proprietária.
- Usar REA/Ghidra para fatos de engenharia reversa.
- Validar mudanças com testes e contra a instalação local.
- Preservar compatibilidade com Addins, Offers, DLCs, saves e mods quando o
  runtime for implementado.

## Decisions

- Primeiro alvo: Linux x86_64.
- Arquitetura futura: core multiplataforma com backends Linux/Windows.
- REA: 6.9.0; Ghidra: 12.2; Temurin JDK: 25.0.5.
- O launcher e os instaladores Windows não serão portados literalmente.
- O catálogo de conteúdo será separado do runtime.
- `AddInItem` e `OfferItem` são tipos distintos.
- `State` e `RequiresAuthorization` permanecem metadados; seus significados
  completos ainda não foram provados.
- Containers ERF/RIM são tratados por versão e codificação da assinatura.
- Layouts ERF V2.0 e V2.1 estão confirmados para leitura limitada; V2.2 ainda
  não é interpretado.

## Work State

### Completed

- REA configurada no OpenCode.
- Ghidra 12.2 e JDK 25 instalados e verificados.
- `DAOrigins.exe` identificado e analisado com REA.
- Launcher e instaladores DLC analisados estaticamente.
- Catálogo de Addins/Offers implementado.
- Inventário de headers ERF/RIM implementado.
- Parser limitado de tabelas V2.0/V2.1 implementado.
- Validador de limites e índice de tabelas V2.0/V2.1 implementado.
- Validação real: 10.160 tabelas suportadas, 263.741 entradas válidas, 0
  problemas; 346 tabelas V2.2 separadas como não suportadas.
- Suíte de testes: 9 testes passando.
- Commits locais:
  - `7257d16 Add content catalog prototype and REA findings`
  - `ff0a157 Add resource container header inventory`

### Active

- Validar o parser V2.0/V2.1 contra todos os containers compatíveis.
- Determinar o layout adicional de ERF V2.2.
- Modelar ordem de override entre packages, modules e Addins.

### Blocked

- Push remoto será feito manualmente pelo usuário; o agente não deve tentar
  autenticar ou executar `git push`.
- Decompilação completa do fluxo de conteúdo ainda limitada por xrefs
  indiretas/ausentes no Ghidra.
- Semântica completa de `State`, autorização e campos V2.2 ainda desconhecida.

## Next Move

Executar o validador em todos os containers V2.0/V2.1 e investigar qualquer
invariante quebrada. Depois investigar V2.2 e construir um índice de recursos
que não copie payloads para o repositório.

## Relevant Files

- `src/dao_port/content_catalog.py`
- `src/dao_port/resource_inventory.py`
- `tests/test_content_catalog.py`
- `tests/test_resource_inventory.py`
- `docs/reverse-engineering/phase-1.md`
- `docs/reverse-engineering/phase-2-launch-and-dlc.md`
- `docs/reverse-engineering/phase-3-content-manager.md`
- `docs/reverse-engineering/phase-4-resource-containers.md`

## Important Context

- Jogo analisado: `DAOrigins.exe`, SHA-256
  `400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd`.
- Instalação local: `/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition`.
- O entry point virtual observado é `0x00DED2EE`; o valor PE RVA é
  `0x009ED2EE`.
- O catálogo real contém 19 AddIns, 9 Offers e 19 itens com `Enabled=1`.
- A instalação contém 10.506 containers ERF/RIM reconhecidos como ERF V2.x:
  10.142 V2.0, 346 V2.2 e 18 V2.1 ASCII.
- Não presumir que strings sem xrefs diretas estejam mortas; o jogo usa
  parsers, tabelas e referências indiretas.
