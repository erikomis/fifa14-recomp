# FIFA 14 — recompilação estática para Android

🌐 [English](README.md) · **Português (BR)**

Um port nativo do **FIFA 14** (Xbox 360, title ID `454109C3`, media ID
`21C7EF7C`) para **Android arm64**, feito por recompilação estática com o
[ReXGlue](https://github.com/rexglue/rexglue-sdk): o código PowerPC do jogo é
traduzido para C++ e compilado em bibliotecas nativas, com gráficos em Vulkan.
Não é um emulador.

Parte da recompilação do *2014 FIFA World Cup Brazil* feita por
[HossEz](https://github.com/HossEz/fifa-world-cup-2014-recompiled) e do port
Android de
[viverdonck-star](https://github.com/viverdonck-star/fifaworldcup14android),
que usam boa parte da mesma engine da EA. Veja [CREDITS.md](CREDITS.md).

> [!WARNING]
> **Alpha inicial.** Roda em um único tablet Android. Sessões longas e a maioria
> dos modos não foram validados, e as quedas de FPS perto do gol ainda estão
> sendo investigadas.

> **Este repositório não contém dados do jogo nem nada traduzido a partir
> deles.** Cada pessoa gera isso localmente, a partir da sua própria cópia
> legítima. Projeto de fã, sem vínculo com a Electronic Arts, EA Sports, FIFA ou
> Microsoft.

## Status

| | |
| --- | --- |
| Android arm64 (Vulkan) | 🧪 dá boot e joga em um tablet |
| Escolha da pasta do jogo (extraída, com `default.xex`) ou `.iso` | 🧪 |
| Controles de toque na tela | 🧪 |
| FPS perto do gol | ⏳ cai, em investigação |
| Outros aparelhos e edições do disco | ❓ não testado |
| macOS | ⏳ ainda sem build funcional do jogo |

## Requisitos

- Mac com Apple silicon (os scripts assumem macOS)
- CMake 3.25+, Ninja, Python 3, um JDK
- Android NDK (usado o r29), SDK Platform 35, Build Tools 35.0.0
- Aparelho arm64 com Android 13+ e Vulkan
- **Sua própria cópia do FIFA 14 de Xbox 360**

## Compilando

Os comandos completos estão no [README em inglês](README.md#building). Em resumo:

1. Clonar o port Android em `reference/` e aplicar os patches de
   `patches/rexglue-sdk/` (o `0001` faz o cache de shaders persistir no Android).
2. Copiar do seu disco para `local_game/` os executáveis listados em
   `game/fifa14_manifest.toml`.
3. Gerar `game/generated/` com `rexglue codegen`.
4. Compilar o SDK e o jogo com o NDK.
5. Gerar o APK com `bash android-app/build-android.sh`.

## Aviso legal

Nenhum arquivo de jogo, código recompilado, APK ou chave é distribuído.
FIFA 14 © Electronic Arts. Licenças: [LICENSE](LICENSE) para o código próprio,
[`licenses/`](licenses/) para o código do qual ele deriva.
