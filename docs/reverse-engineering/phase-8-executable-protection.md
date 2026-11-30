# Fase 8 — Proteção do executável

## Resultado

O `DAOrigins.exe` da instalação Steam é um PE32 com a seção de código cifrada em
repouso. Isso explica por que as buscas anteriores por strings e por labels
GFF4 no código não encontravam referências: o código que as usaria não está
legível no arquivo.

```text
arquivo           10.594.144 bytes
SHA-256           400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd
formato           PE32 (i386), image base 0x00400000
entry point RVA   0x009ED2EE  ->  VA 0x00DED2EE
```

Tabela de seções (RVA, tamanho virtual, tamanho bruto, características):

```text
.text   RVA 0x001000  vsize 0x6D86AA  raw 0x6D9000  CODE | EXEC | READ
.rdata  RVA 0x6DA000  vsize 0x115120  raw 0x116000  READ
.data   RVA 0x7F0000  vsize 0x05DAE8  raw 0x02E000  READ | WRITE
.tls    RVA 0x84E000  vsize 0x00008E  raw 0x001000  READ | WRITE
.rsrc   RVA 0x84F000  vsize 0x11A4AC  raw 0x11B000  READ
.reloc  RVA 0x96A000  vsize 0x0820A2  raw 0x083000  READ
.bind   RVA 0x9ED000  vsize 0x05C000  raw 0x05C000  EXEC | READ
```

Entropia por bloco de 64 KB (REA `inspect_byte_entropy`, janela de 1 MB a
partir do início de `.text`):

```text
.text   0x001000..0x6D9FFF   7,997 em todos os blocos medidos
.bind   0x9ED000..0xA48FFF   7,996 no arquivo inteiro
.rdata  0x6DA000..0x7EFFFF   4,985 no arquivo inteiro
```

Código x86 normal fica perto de 6,0–6,5; 7,997 é indistinguível de dados
aleatórios. Os 7,18 MB de `.text` são o único grande bloco com essa entropia.

O ponto de entrada está em `.bind`, não em `.text`. Os primeiros bytes de
`.bind` são código real:

```text
0x00DED000  55 8B EC 5D C3                 push ebp; mov ebp, esp; pop ebp; ret
0x00DED005  55 8B EC 83 EC 30              push ebp; mov ebp, esp; sub esp, 0x30
0x00DED00B  8B 45 08 ... 0F B7 00           lê um word do argumento
0x00DED011  3D 4D 5A 00 00                 cmp eax, "MZ"
0x00DED01C  3D 50 45 00 00                 cmp eax, "PE"
```

Ou seja, `.bind` começa com um validador de cabeçalho PE. No ponto de entrada:

```text
0x00DED2EE  53 51 52 56 57 55             push ebx, ecx, edx, esi, edi, ebp
0x00DED2F4  8B EC                          mov ebp, esp
0x00DED2F6  81 EC 00 10 00 00              sub esp, 0x1000
0x00DED2FC  C7 45 80 EC EA DE 00           mov dword [ebp-0x80], 0x00DEEAEC
0x00DED303  B9 C2 00 00 00                 mov ecx, 0xC2
0x00DED308  F3 A5                          rep movsd        ; 0xC2 * 4 = 776 bytes
```

O stub copia 776 bytes de `0x00DEEAEC` para a pilha, decifra e executa. É o
padrão do invólucro de DRM da Steam (CEG/SteamStub).

A tabela de imports está intacta e aponta para as DLLs do jogo, o que descarta
um packer clássico (que reduziria os imports a `LoadLibrary`/`GetProcAddress`):

```text
KERNEL32(152) USER32(51) GDI32(21) ADVAPI32(10) WINMM(1) NETAPI32(1)
VERSION(3) SHELL32(2) PSAPI(1) WS2_32(36) ole32(1) OLEAUT32(4)
d3d9(1) d3dx9_36(11) DINPUT8(1) fmod_event(32) fmodex(35)
PhysXLoader(3) NxCharacter(2) NxCooking(5) SpeedTreeRT(61) umbra(44) binkw32(15)
```

O Ghidra recupera 538 procedimentos: 411 imports externos, 120 endereços em
`.text` e 7 em `.bind`. Para 7,18 MB de código, 120 procedimentos é ordens de
grandeza abaixo do esperado.

`.rdata` está legível: entropia 4,985 e 11.530 strings tipadas. Ainda assim,
strings como `packages\core\override\`, `AddIns\`, `ExtendedModuleUID` e o pool
de atributos em `0x00AEC700` não têm referência direta, e os labels GFF4 da
grade de navegação (`3086`, `3087`) não aparecem como imediato em `.text`:

```text
busca por "0E 0C 00 00" (3086): 1 ocorrência, em .rsrc, nenhuma em .text
busca por "B0 F9 AD 00" (packages\core\override\): 0 ocorrências
busca por "4C FA AD 00" (AddIns\): 0 ocorrências
```

## Interpretação

O executável usa o invólucro de DRM da Steam: `.text` fica cifrado no disco e é
decifrado na memória pelo stub de `.bind` durante a inicialização. O arquivo em
disco, portanto, não contém a lógica do jogo em forma analisável.

Isso reorganiza o que já sabíamos:

- as buscas negativas por `ARL`/`NAVI` e por xrefs do pool de atributos não são
  evidência de ausência de código; são consequência da cifragem;
- a descoberta do pool de atributos e das strings do manifest continua válida,
  porque veio de `.rdata`, que está em texto claro;
- toda a engenharia reversa de formato feita até aqui (ERF/RIM, GFF4,
  `ARL`/`NAVI`, `.opf`, `.phy`, `.rml`) veio dos dados e não depende do
  executável.

## O que isso muda

As confirmações que dependem de código — ordem de busca dos containers,
semântica de `AreaGridData`, ativação de módulos e Addins, `Priority`,
`ExtendedModuleUID` — não podem ser obtidas estaticamente deste binário. Elas
exigem uma das duas rotas:

1. dump da imagem já decifrada de um processo em execução, feito pelo usuário
   em uma sessão local (Windows ou Wine), seguido de reanálise no Ghidra;
2. observação em runtime (log, hook, trace) do comportamento real.

Nenhuma das duas faz parte do port e nenhuma distribui bytes do jogo.

## Próximo alvo

- Manter o port baseado em formato e validação empírica contra a instalação,
  que é o que sustenta os leitores atuais.
- Se a análise de código for retomada, começar pelo dump da imagem decifrada e
  registrar apenas fatos, sem guardar ou distribuir bytes do executável.
- Não repetir buscas de strings/labels no `.text` do arquivo em disco: o
  resultado negativo já está explicado.
