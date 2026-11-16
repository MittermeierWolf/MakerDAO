# Fase 4 — Containers de recursos

## Inventário inicial

Uma varredura somente de nomes, extensões, tamanhos e primeiros 32 bytes da
instalação encontrou aproximadamente:

| Extensão | Quantidade |
|---|---:|
| `.erf` | 503 |
| `.rim` | 10.003 |

Também existem arquivos `.gpu.rim`, que entram na família RIM apesar da
extensão composta.

As principais áreas de distribuição são:

```text
packages/core/
packages/core_ep1/
modules/single player/
Addins/*/
```

## Assinatura observada

Os primeiros 16 bytes dos exemplos analisados decodificam como UTF-16LE em
duas versões observadas:

```text
ERF V2.0
ERF V2.2
ERF V2.1
```

Isso aparece tanto em arquivos com extensão `.erf` quanto `.rim` e
`.gpu.rim`. Portanto, a extensão não deve ser usada como único discriminador
do parser.

Na primeira varredura, foram encontrados 10.506 containers candidatos. As
versões observadas foram:

| Assinatura | Quantidade |
|---|---:|
| `ERF V2.0` UTF-16LE | 10.142 |
| `ERF V2.2` UTF-16LE | 346 |
| `ERF V2.1` ASCII | 18 |

Todas pertencem à família `ERF V2.x`, mas a versão e a codificação da
assinatura devem ser preservadas porque podem indicar layouts diferentes.

O restante do cabeçalho inicial contém palavras little-endian que parecem
descrever contagem, offsets ou versão do container, mas seus significados
ainda não foram confirmados. O projeto não deve nomeá-las como campos
definitivos antes de comparar vários arquivos e validar os índices internos.

## Ferramenta criada

Foi criado `src/dao_port/resource_inventory.py`. Ele:

- percorre apenas arquivos `.erf`, `.rim` e `.gpu.rim`;
- lê no máximo 32 bytes por arquivo;
- registra assinatura e palavras de cabeçalho little-endian;
- não extrai payloads;
- não interpreta scripts ou recursos;
- gera JSON para uso futuro pelo Resource Manager.

Uso:

```bash
.venv/bin/dao-content-resource-inventory \
  "/caminho/para/Dragon Age Ultimate Edition" --pretty
```

O entry point ainda pode ser chamado diretamente enquanto o comando de
console não estiver registrado:

```bash
.venv/bin/python -m dao_port.resource_inventory \
  "/caminho/para/Dragon Age Ultimate Edition" --pretty
```

## Próximo alvo

O próximo passo é comparar os cabeçalhos e índices de vários containers para
determinar:

1. contagem de entradas;
2. tabela de recursos;
3. nomes internos;
4. offsets e tamanhos;
5. compressão;
6. diferenças entre `.erf`, `.rim` e `.gpu.rim`;
7. ordem de override entre `packages`, `modules` e `Addins`.

O parser de tabela já foi implementado para os layouts confirmados V2.0,
V2.1 e para a tabela estrutural V2.2. Ele lê nomes, offsets e tamanhos das
entradas sem ler os payloads. A camada de proteção do payload V2.2 continua
sem interpretação.

Também existe um modo de validação que verifica nomes, duplicatas, limites da
tabela e se `offset + stored_bytes` permanece dentro do arquivo. Ele não lê o
conteúdo dos payloads.

```bash
.venv/bin/dao-content-resource-inventory \
  "/caminho/para/Dragon Age Ultimate Edition" \
  --validate --pretty
```

## V2.2 — estrutura observada

Amostras V2.2 possuem dados adicionais depois do cabeçalho comum:

- um contador/campo adicional em `0x20`;
- um valor adicional em `0x24`;
- um bloco de 16 bytes que aparenta ser um hash/identificador;
- nomes UTF-16LE em uma região posterior;
- campos de tamanho e hashes adicionais junto às entradas;
- payloads que não apresentam a mesma assinatura ou plaintext dos containers
  V2.0/V2.1.

O Toolset Wiki descreve esses campos como flags, module ID e digest de senha.
As amostras locais são consistentes com essa estrutura: a tabela começa em
`0x38`, cada entrada ocupa 76 bytes e o primeiro payload começa no fim da
tabela. O parser registra esses metadados, mas não interpreta flags de
proteção e não tenta descriptografar/descomprimir o conteúdo.

Para inspecionar uma tabela específica:

```bash
.venv/bin/dao-content-resource-inventory \
  "/caminho/para/container.erf" \
  --entries "/caminho/para/container.erf" --pretty
```

Nenhum payload será extraído para o repositório. A implementação do parser
deve continuar sendo código original que lê a instalação fornecida pelo
usuário.
