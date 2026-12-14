# Fase 42 — Estado do port e decisão sobre o motor de física

Este documento fecha duas perguntas de uma vez: **onde o port está hoje** (com
números medidos nesta máquina) e **o que fazer com a física** — reescrever, como está
sendo feito, ou usar um motor pronto (Jolt/PhysX).

Regra do projeto que continua valendo: cada afirmação abaixo é fato medido ou
inferência marcada. Nada de "deve ser".

---

## 1. Onde o port está

### O que já funciona de ponta a ponta

```
dao-game  →  menu real (startmenu2.gfx) → escolher origem → área carregada
          →  câmera livre e a pé (nav + colisão) → conversar (T) → escolher resposta (1-9)
```

| Etapa | Estado | Como foi verificado |
| --- | --- | --- |
| Menu inicial | real, seis linhas do `.gfx`, foco por teclado, `Load Game` apagado sem save | `native/build/menu/title.png` + `dao-game --shot` |
| Escolher origem | seis origens, cada uma com a sua área | `dao-game --activate --pick N --dry-run` |
| Carregar área | 57 criaturas em `bhn100ar_castle_cousland` (56 com geometria, 1 payload protegido pulado) | saída do `dao-area-view` |
| Corpos/atores | corpo montado por peças do race/gender certos, 399.404 vértices / 511.273 triângulos na área toda | render + medidas de z por peça |
| Andar | nav decide o que é andável, colisão só veta o passo; `--walk`/`F` alterna | `--interactive`, contador `BLOCKED` |
| Conversar | `T` abre, `Espaço` avança, `1`-`9` escolhem resposta, `Esc` fecha | `dao: bhn100cr_guard_guard4: …` no terminal |
| HUD | geometria em espaço de tela, blending, fonte TTF via FreeType | 1920×1080 conferido por imagem |
| Render GPU | Vulkan headless (`--backend vulkan --offscreen`) e janela (`--present`) | quadro gravado + `--present` |

### Custos medidos (não estimados)

- Software, 1920×1080, 40 criaturas: **19,6 ms/quadro** = `draw` 2,8 ms + `resolve`
  15,9 ms. O `resolve` do backend por software **é** a rasterização; é o que explica
  "5% com a câmera vazia, 70% com um modelo na frente".
- `--present` (Vulkan): vsync dita o ritmo, sem readback, utilização baixa.
- Menu: superfície 1024×768 escalada pela SDL para a janela (o filme é 4:3).

### Testes (estado atual)

- `ctest --test-dir native/build` → **37/37**.
- `.venv/bin/pytest` → **425**.
- Paridade Python↔C++ do VM de script: 253/253 scripts.

### Lacunas conhecidas (ordem de importância)

1. **Não há troca de área.** A ação existe (`DoAreaTransition`, 745) e o VM já
   registra o pedido, mas o host não carrega a área destino e nenhum gatilho do
   castelo chega a pedir isso com `EVENT_TYPE_ENTER` — o caminho real passa por
   tabela de plot (`GetPlotEntryName`, 665).
2. **O VM não repassa eventos** (`HandleEvent`, 121): sem registro de script por
   objeto, o que o handler faria não acontece.
3. **Jogador não é uma criatura.** Não há corpo do jogador nem chargen; a câmera a pé
   é o "personagem".
4. **Física de verdade não existe.** Nav + veto de colisão dão o mínimo para andar;
   nada cai, nada desliza, nada empurra. É o assunto do resto deste documento.
5. Cabelo (`.mop`), mãos claras, semântica completa de material, `.phy` só lido como
   dado (nunca usado como colisão em runtime).

---

## 2. O que a física do jogo realmente é (fatos já registrados)

Nada disso é escolha nossa — é o formato do jogo:

| Dado | Onde | Formato | Doc |
| --- | --- | --- | --- |
| Formas de colisão de modelo/hierarquia | `.phy` | GFF4 `PHY V0.1`, com chunks **`NXS`/`MESH`** (mesh cozida do PhysX) | fase 38 + `dao_port/phy_scene.py` |
| Cena de física por objeto | `.opf` | shapes/actors/scene (esferas, caixas, cápsulas, convexos) | fase 38 + `dao_port/opf_scene.py` |
| Física estática da área | `.arl` campo `3745` | blob **`NXUSTREAM`** — serialização do PhysX 2.x (`Ageia/PhysX 2.8`) | fase 38 |
| Andável | `.arl` grid de navegação | nosso leitor próprio | fase 34 |

Consequência dura: **nenhum PhysX moderno lê isso.** O PhysX 3 já mudou o formato de
serialização, e o PhysX 5 não abre NxuStream 2.8. Então:

> Ler o dado cozido do jogo é trabalho nosso, com qualquer motor que se escolha.
> O que um motor pronto resolve é o **solver e o broadphase**, não o carregamento.

Isso muda a pergunta: não é "reescrever ou usar", é "usar motor pronto **e** manter
nossos leitores".

---

## 3. Decisão: usar um motor pronto, e qual

Comparação considerando o que o projeto precisa (corpos rígidos, convexos, mesh
estática, controlador de personagem, multithread, Linux, GPLv3-compatível, sem CUDA
obrigatória):

| Critério | Nosso código atual | **Jolt Physics** | NVIDIA PhysX 5 |
| --- | --- | --- | --- |
| Licença | nossa (GPLv3) | **MIT** (compatível) | **BSD-3** (compatível) |
| Linguagem/integração | já é C++20 nosso | C++, CMake, sem dependências | C++, CMake pesado, mais camadas |
| GPU | não | não (CPU, multithread) | sim, via **CUDA** (fora do escopo: usuário quer GPU pra render, não pra simulação NVIDIA-only) |
| Controlador de personagem | colisão por passo, nosso | `CharacterVirtual` pronto | `PxController` pronto |
| Uso em jogo lançado | — | Horizon Forbidden West, Death Stranding 2 | muitos, ecossistema Omniverse |
| Custo de adoção | — | baixo: 3 tipos de shape + 1 controlador | médio: inicialização, PVD, escala de mundo |
| Aderência ao DAO original | — | não precisa casar versão | **idem**: casar com PhysX 2.8 não traz nada, porque não carregamos a cena cozida dele |

**Decisão: Jolt Physics**, com nossos leitores de `.phy`/`.opf`/`.arl` alimentando a
cena. Motivos, em ordem:

1. O que o jogo cozinha é geometria (convexos e triangle mesh); Jolt come esses dois
   direto, sem conversão para formato proprietário.
2. MIT elimina qualquer dúvida de licença num projeto GPLv3 e não traz CUDA nem
   binários da NVIDIA para o produto.
3. `CharacterVirtual` cobre exatamente o que o DAO fazia com o controlador do PhysX 2.8
   (cápsula, step offset, slope limit) — é o "andar" que hoje é feito à mão.
4. Multithread desde o desenho, o que combina com a exigência do projeto de explorar
   hardware moderno em vez de imitar os limites de 2009.

**PhysX 5 fica como alternativa documentada**, não como plano: só passa a fazer
sentido se aparecer necessidade de simulação em GPU ou de deformáveis. Sua vantagem
real (GPU) não é vantagem aqui — o gargalo medido é rasterização, não física.

Registro: `THIRD_PARTY.md` só ganha a linha do Jolt **quando o código entrar**, com
commit e versão. Decisão sem código não é dependência.

---

## 4. Plano de integração (etapas verificáveis)

Cada etapa é um commit com teste; nenhuma delas reescreve o que já funciona antes da
anterior estar verde.

1. **`dao-physics-probe` (só leitura).** Carrega `.phy`/`.opf` da área e despeja os
   shapes em JSON (kind, dimensões, vértices) — comparação com o oráculo Python
   existente. Sem motor. Serve para provar que o dado sai completo.
   **Feito (fase 42.1):** `native/tools/dao-physics-probe.cpp` +
   `native/tools/compare_physics_probe.py`; paridade de digest nos 4 cenários
   (`lak401d` completo/`--no-static`/`--no-models` e `den510c` sem `.opf`).
2. **Jolt atrás de uma interface nossa** (`dao::physics::World`), com backend
   "nulo" e backend Jolt. O jogo continua no backend nulo; o build passa a linkar
   Jolt (linha em `THIRD_PARTY.md` neste commit).
   **Feito (fase 42.2):** Jolt vendido em `native/third_party/JoltPhysics/`
   (MIT, `188b780e`), backends `make_null_world()`/`make_jolt_world()`, teste
   hermético `dao-physics-world-tests` (queda de caixa em piso caixa/malha).
3. **Estática da área no Jolt.** ARL `NxuStream` (fase 38 já decodifica a tabela de
   objetos) → triangle mesh/convexos no Jolt; teste: soltar uma caixa em
   `lak401d` e conferir que ela repousa no piso **visual** (3,83 m), não no 1,256 do
   nav — é o defeito já registrado.
   **Feito (fase 42.3):** a estática real vem do `.opf` + `.phy` já validados
   (não do `NxuStream`, redundante e não decodificado) via `world_builder.cpp`;
   `dao-physics-drop` solta a caixa e ela dorme no piso de colisão a <1 cm do
   `height_at` do oráculo. O "1,256 vs 3,83" era rampa + dois sistemas de
   coordenadas (coerente desde a fase 39.2).
4. **Controlador de personagem.** Trocar o veto por passo atual pelo
   `CharacterVirtual`, mantendo o nav como fonte de "é andável"; teste: subir rampa,
   parar em parede, não atravessar borda.
   **Motor feito (fase 42.4):** `dao::physics::Character` (cápsula Z-up) nos
   backends nulo/Jolt, testes de rampa/parede/borda e `dao-physics-walk` na
   estática real. **Navegação feita (fase 42.5):** `dao-physics-walk --to`
   segue a rota do `find_path` com o `CharacterVirtual`. **Falta:** trocar o
   `WalkGate` do shell por ele.
5. **Corpos dinâmicos por ator** (cápsula + empurrão), depois props. Só então falar em
   "física do jogo".
   **Mecanismo feito (fase 42.6):** o `CharacterVirtual` empurra corpos dinâmicos
   (camada `MOVING`); teste hermético + `dao-physics-walk --push` (cápsula em pé
   empurrada 4,9 m em `lak401d`). **Falta:** ligar os atores reais lendo o `.phy`
   e confirmar o eixo da cápsula no dado.

Fora do plano até prova contrária: ragdoll, veículos, deformáveis, física em GPU.

---

## 5. O que NÃO fazer

- **Não tentar casar a versão do PhysX do jogo.** A cena cozida é 2.8; nenhum motor
  atual a abre. Reimplementar 2.8 seria reescrever física — exatamente o que esta
  decisão evita.
- **Não converter dado para formato proprietário de motor**: o `.phy` do jogo já é
  geometria; converter só adiciona uma etapa que pode mentir.
- **Não colocar CUDA no produto** (regra do projeto: GPU para renderizar, não
  dependência de fornecedor).
- **Não deixar o nav e o solver divergirem**: o nav decide "é andável" (dado do jogo),
  o Jolt resolve o contato. Se um dia discordarem, o documento de fase 34 é a
  referência de quem manda em quê.
