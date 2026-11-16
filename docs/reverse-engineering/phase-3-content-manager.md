# Fase 3 — Catálogo de conteúdo e gerenciador de recursos

## Resultado principal

O executável principal contém sinais explícitos de que o catálogo de DLC e o
gerenciador de recursos são subsistemas próprios da engine. Os nomes de
configuração não são apenas artefatos do launcher.

Strings observadas no `DAOrigins.exe`:

```text
DragonAge.ini
DragonAgeAddInsXML
AddInItem
ExtendedModuleUID
RequiresAuthorization
Enabled AddIn: %s.
Initialize - Resource Manager
Failed to initialize ResourceManager
Shutdown - Resource Manager
ModuleResourceManager
Dragon Age::FileIO
Dragon Age::Streaming
```

Isso fornece uma primeira especificação comportamental para o port:

```text
configuração → catálogo de AddIns/Offers → módulos habilitados
            → ModuleResourceManager → FileIO/Streaming
            → recursos do jogo
```

## Inventário estrutural local

Foi feita uma leitura estrutural somente dos manifests locais, sem copiar seus
conteúdos para o repositório:

| Categoria | Arquivos de manifest | Itens estruturais observados |
|---|---:|---:|
| `Addins` | 19 | 19 `AddInItem` |
| `Offers` | 9 | 9 `OfferItem` |
| Total | 28 | 28 itens |

Os manifests de `Offers` usam um elemento diferente de `AddInItem`:

```xml
<OfferItem ...>
```

Portanto, o catálogo deve ter pelo menos dois tipos de registro:

- conteúdo instalado/habilitável (`AddInItem`);
- oferta/apresentação de conteúdo (`OfferItem`).

## Awakening

Foram encontrados quatro AddIns relacionados ao módulo de Awakening:

| UID | ExtendedModuleUID | Priority | Enabled | State | RequiresAuthorization |
|---|---|---:|---:|---:|---:|
| `DAO_PRC_DRK_EP1` | `DAO_PRC_EP_1` | 502 | 1 | 2 | 1 |
| `DAO_PRC_GIB_EP1` | `DAO_PRC_EP_1` | 450 | 1 | 2 | 1 |
| `DAO_PRC_LEL_EP1` | `DAO_PRC_EP_1` | 512 | 1 | 2 | 1 |
| `DAO_PRC_STR_EP1` | `DAO_PRC_EP_1` | 502 | 1 | 2 | 1 |

Esses registros não são o módulo principal de Awakening em si; são AddIns de
recompensas/conteúdo que dependem do módulo `DAO_PRC_EP_1`. O port deverá
diferenciar:

```text
DAO_PRC_EP_1       módulo/base de Awakening
DAO_PRC_*_EP1      conteúdo relacionado a Awakening
```

## Prioridade e estado

O campo `Priority` não deve ser tratado como simples informação de interface.
Ele provavelmente participa da ordem de resolução de overrides, scripts,
recursos e eventos.

Os campos que precisam ser modelados desde cedo são:

```text
UID
Name
ExtendedModuleUID
Priority
Enabled
State
RequiresAuthorization
Format
BioWare
```

Para `OfferItem`, também será necessário preservar pelo menos:

```text
Presentation
```

Os títulos e descrições localizados devem ser lidos do manifest, mas não
precisam ser incorporados ao código do port.

## Limitação da análise de referências

Embora os nomes tenham sido encontrados pelo Ghidra, as consultas de xrefs
para essas strings retornaram vazias. Isso não prova que sejam dados mortos.
As limitações mais prováveis são:

- parsing XML através de tabelas e ponteiros indiretos;
- strings acessadas por offsets calculados;
- objetos e dados não classificados como referências diretas;
- referências removidas ou não recuperadas pelo auto-analysis;
- uso através de uma camada de reflection/parser própria.

Consequentemente, o próximo passo não deve ser procurar apenas xrefs diretas
para `DragonAgeAddInsXML`. Será mais produtivo buscar:

1. funções de parsing XML;
2. funções que usam `CreateFileW`, `ReadFile` e `GetPrivateProfileStringW`;
3. funções próximas às mensagens de inicialização do Resource Manager;
4. classes relacionadas a `ModuleResourceManager`;
5. chamadas que abrem arquivos `.erf`, `.rim`, `.dazip` e manifests.

## Implicações para a arquitetura do port

O primeiro componente original do port não deverá ser o renderer. O melhor
protótipo inicial passa a ser um **Content Catalog** multiplataforma capaz de:

1. encontrar a raiz da instalação fornecida pelo usuário;
2. ler manifests de `Addins` e `Offers`;
3. validar campos obrigatórios;
4. construir dependências por `ExtendedModuleUID`;
5. ordenar itens por prioridade;
6. calcular o conjunto habilitado;
7. informar quais módulos e recursos devem ser montados;
8. produzir diagnósticos reproduzíveis sem executar o jogo original.

Esse protótipo pode ser validado contra a instalação local antes de existir
qualquer renderer ou loop de gameplay.

O protótipo inicial foi implementado em
`src/dao_port/content_catalog.py`. Ele já foi validado contra a instalação
local e encontrou 28 itens sem diagnósticos de erro. Os testes usam fixtures
sintéticas e não incluem manifests ou assets do jogo. O ambiente atual não
possui `pytest`; a validação executada usou `compileall` e verificações
manuais da biblioteca.

## Evidências REA

- `DragonAge.ini`: `ev_2d5a3f4278d7e16f4fdec5a7ebf7d4e69f92ccfd20dea255ecfb82c7e15ccdb3`
- `DragonAgeAddInsXML`: `ev_fd4828589d8cbf21a59b8e88fc8bb54bd185ef38481a9a78c006b34c954e5f88`
- `AddInItem`: `ev_4640cd2041c2bba34e60a9ed8923bd0c7df3d2d96da7a596da7a7f67c6cd5aeb`
- `Resource Manager`: `ev_529bd50cc4dba94cb58ccfeced5746d0167858f292a0e872fd7dd9b6a2ad7693`
- `ModuleResourceManager`: `ev_8bbe96b4b1c52c5f1ae32bac561441e92a4570e59ecaa110d586813fb36ef8f8`
- `RequiresAuthorization`: `ev_c21331025a644cafb40173961fc602580b8fe274ac714f240fa0598ce11cb25b`
- `Enabled AddIn`: `ev_350836bdd191ada5c7e42f748f182f041578cf4202e442eb44e6b136ccf0a3f4`
