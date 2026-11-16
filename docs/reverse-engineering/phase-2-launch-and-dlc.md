# Fase 2 — Launcher, instaladores e DLCs

## Conclusão

O launcher e os instaladores de DLC são componentes de distribuição e
configuração, não o núcleo do runtime do port. Eles são importantes para
entender o fluxo de inicialização e o estado de conteúdo, mas não devem ser
portados literalmente.

O port deverá iniciar diretamente um runtime próprio e consumir a instalação
de dados do usuário. A lógica equivalente necessária é:

1. localizar a instalação e os diretórios de dados;
2. reconhecer os manifests de `Addins` e `Offers`;
3. ordenar e habilitar conteúdo conforme `Priority`, `Enabled` e `State`;
4. resolver dependências entre o jogo base, Awakening e DLCs;
5. carregar recursos de módulos adicionais;
6. preservar saves e identificadores de conteúdo.

Não é necessário executar `DAUServiceSetup_Steam.exe` ou
`DAOU_UpdateAddinsXML_Steam.exe` no Linux para o port. Esses executáveis são
instaladores Windows auxiliares.

## Launcher

Arquivo analisado:

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/DAOriginsLauncher.exe
```

| Campo | Valor |
|---|---|
| SHA-256 | `583f3e4c24ad7d79ea1ec10922a704793067bf9498b6b1095e20d90fa09c2698` |
| Formato | PE32 x86 |
| Tamanho | 1.246.440 bytes |
| Imports | 442 |
| Delay imports | 2 |
| Imphash | `9e98fa2da6184d0c0e0100d99a5ab263` |
| PDB referido | `Autorun.pdb`, age 8, estado desconhecido |

O launcher importa `CreateProcessW`, `GetCommandLineW`, `SetCurrentDirectoryW`,
`GetModuleFileNameW`, `ShellExecuteW` e APIs de janela. Isso é compatível com
um componente que prepara o diretório de trabalho e inicia outro processo.

Também importa `WININET.dll` e possui strings como:

- `CheckNewsUpdate`;
- mensagens de falha de download;
- parser de XML;
- configurações de atualização/notícias.

O trace da REA encontrou uma referência a `CreateProcessW` em `0x00489320`,
mas o Ghidra não associou esse endereço a um procedimento completo. Portanto,
é possível confirmar a capacidade de criação de processos, mas ainda não a
linha de comando exata usada para iniciar `DAOrigins.exe`.

As buscas por `DAOrigins.exe`, `DAUService`, `UpdateAddins` e `Steam` não
encontraram strings definidas pelo Ghidra. Esses valores podem estar em
recursos, XML externo, dados comprimidos ou construídos dinamicamente.

## Instalador do serviço/updater

Arquivo:

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/redist/DAUServiceSetup_Steam.exe
```

Identidade:

| Campo | Valor |
|---|---|
| SHA-256 | `098194b17fe3f1f220aedced0ea94c09abac0eca4cb171e6d4cb22a52ae39032` |
| Tamanho | 145.992 bytes |
| Formato | PE32 x86 |
| Imports | 155 |
| Imphash | `7fa974366048f9c551ef45714595665e` |
| Tecnologia | Nullsoft NSIS 2.46 |
| Elevação | `requireAdministrator` |

Strings identificam o programa como:

```text
Dragon Age Updater Installer for Steam
Dragon Age: Origins
```

Imports relevantes são APIs de registro, arquivos, janelas, shell e COM. O
executável é nativo, não .NET/CLI, e não contém metadados gerenciados.

## Atualizador de AddIns XML

Arquivo:

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/redist/DAOU_UpdateAddinsXML_Steam.exe
```

Identidade:

| Campo | Valor |
|---|---|
| SHA-256 | `6f8ea7cd1f02af8a9c635290ae7169c8728364238a6d7782974279774772c124` |
| Tamanho | 127.459 bytes |
| Formato | PE32 x86 |
| Imports | 155 |
| Imphash | `7fa974366048f9c551ef45714595665e` |
| Tecnologia | Nullsoft NSIS 2.46 |
| Elevação | `asInvoker` |

Strings identificam o programa como:

```text
Dragon Age Addins XML Updater
Dragon Age: Origins
```

Ele possui a mesma superfície de imports do instalador anterior e também é
um executável nativo, não um assembly .NET.

## Conteúdo Ultimate Edition observado

A instalação já contém manifests e conteúdo de DLC, inclusive módulos
relacionados a Awakening. Exemplos observados:

```text
Addins/dao_prc_ep_1/
Addins/dao_prc_drk_ep1/
Addins/dao_prc_gib_ep1/
Addins/dao_prc_lel_ep1/
Addins/dao_prc_str_ep1/
```

O manifesto de `dao_prc_ep_1` e os recursos associados mostram que Awakening
não é apenas um instalador externo: ele é um módulo adicional com recursos
próprios, incluindo áreas, scripts, áudio, vídeos, texturas e arquivos ERF/RIM.

Os manifests também possuem metadados como:

- `UID`;
- `ExtendedModuleUID`;
- `Priority`;
- `Enabled`;
- `State`;
- `RequiresAuthorization`;
- pastas de recursos adicionais.

Isso é diretamente relevante ao port. O runtime deve tratar DLCs como uma
camada de conteúdo carregável e não como arquivos isolados sem ordem ou
dependências.

## O que não fazer

- Não executar os dois instaladores no Linux para tentar “ativar” o port.
- Não reproduzir o serviço Windows, registro do Windows ou o instalador NSIS.
- Não assumir que a presença de uma pasta significa que o DLC está habilitado.
- Não distribuir os manifests ou assets proprietários no repositório.
- Não depender do launcher Windows como parte do runtime nativo.

## Próxima etapa técnica

O próximo foco deve ser o **gerenciador de conteúdo**, começando por arquivos
que já existem na instalação:

1. inventariar `Addins/*/manifest.xml` e `Offers/*/manifest.xml`;
2. extrair somente metadados estruturais — UID, dependências, prioridade,
   estado e caminhos — sem copiar conteúdo proprietário para o Git;
3. identificar no `DAOrigins.exe` as funções que leem `DragonAge.ini`,
   `DragonAgeAddInsXML` e manifests;
4. correlacionar essas funções com o `Resource Manager`, `FileIO` e
   `Streaming`;
5. definir uma representação multiplataforma para o catálogo de DLCs.

## Evidências REA

- Launcher imports:
  `ev_c67e6c52df54f739c5456493c7a289cce8ec20701b6cdec8eef0b0bd16d5d147`
- Launcher trace de `CreateProcessW`:
  `ev_ef4d5da6c855c8b54ec7c393b7ee73b65729914d4471f6b505e4636801c8b4e4`
- Serviço/updater imports:
  `ev_231ecfc1eeb8d970d26466140ffbd14cd0d6156ad72de087c5c7b2a0c8e5122f`
- AddIns XML updater imports:
  `ev_3d0d1deff4abfa3742e98ee0c6758b71649a3c2474298318984b28649db9d46d`
