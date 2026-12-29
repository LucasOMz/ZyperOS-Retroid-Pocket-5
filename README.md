# Port independente do ZyperOS para o Retroid Pocket 5

**Este é um projeto independente de portabilidade: ele leva o [ZyperOS](https://github.com/tarikbc/ZyperOS) para o Retroid Pocket 5 (RP5), e só para ele.**

Não é o ZyperOS oficial. O projeto original, de Tarik Caramanico, não fez, não aprova e não dá suporte a este port. Se algo falhar no seu RP5, abra um problema [neste repositório](https://github.com/LucasOMz/ZyperOS-Retroid-Pocket-5/issues), não no do ZyperOS.

*[English below](#in-english)*

> [!WARNING]
> **Em desenvolvimento**, experimentado em um único aparelho. As versões para baixar ficam em [Releases](https://github.com/LucasOMz/ZyperOS-Retroid-Pocket-5/releases).

## Em que pé está

Última atualização: 29 de dezembro de 2026.

| Parte | Situação no RP5 |
|---|---|
| Iniciar pelo cartão SD | ✅ Funciona |
| Abertura animada, sem menu nem linhas de texto | ✅ Funciona no painel 1 |
| Tela e menu inicial | ✅ Funciona |
| Botões, analógicos e gatilhos | ✅ Funciona |
| Brilho (HOME + Volume) | ✅ Funciona |
| Wi-Fi | ✅ Funciona |
| Transferência de arquivos por USB | ✅ Funciona |
| Som nos alto-falantes | ✅ Funciona |
| Som no fone (P2) | ✅ Funciona |
| Botões de volume | ✅ Funcionam |
| Volume e brilho dentro dos jogos, com a barra | ✅ Funciona |
| Pasta Ports e PortMaster | ✅ Funcionam |
| Bateria | ✅ Funciona |
| Ventoinha com três perfis | ✅ Funciona |
| Luzes dos analógicos | ✅ Funciona |
| Suspensão pelo botão power | ✅ Funciona |
| Bluetooth: fones | ✅ Funciona |
| Bluetooth: controles | 🧪 Feito, falta confirmar no aparelho |
| GameCube (Dolphin) | ✅ Funciona |
| PlayStation 2 (ARMSX2) | ✅ Funciona, com a BIOS do seu próprio console em `Bios/pcsx2/bios` |
| Vulkan nos emuladores que têm essa opção: PSP, PlayStation 2, GameCube, Dreamcast, NAOMI, Atomiswave, Nintendo 64 e PlayStation (núcleo SwanStation) | 🧪 Feito, falta experimentar no aparelho. O jogo que não iniciar em Vulkan passa sozinho para OpenGL ES |
| Demais consoles: PSP, Dreamcast, Nintendo 64, PlayStation, Saturn, Nintendo DS, Java, OpenBOR, ScummVM, Mega Drive, SNES, Game Boy e outros | 🧪 Compilados para o RP5, falta experimentar no aparelho |
| Steam, como um console na tela inicial | ✅ Funciona: login, Wi-Fi e controle nos jogos (testado no Terraria). QR code e desempenho ainda em teste |

## O aparelho

| | |
|---|---|
| Processador | Snapdragon 865 (SM8250) |
| Vídeo | Adreno 650, com o driver livre Freedreno |
| Tela | 1920 × 1080 |
| Início | Pelo cartão SD, com o U-Boot da Retroid ou o [OpenABL](https://github.com/OpenHandheldCollective/OpenABL) |

O RP5 saiu com dois painéis, e o início não tem como saber qual é o seu. O cartão começa no **painel 1** (CH13726A), o testado. Se a tela ficar preta, crie um arquivo vazio chamado `panel2` na partição `RP5BOOT` do cartão para usar o **painel 2** (Visionox), que ainda não foi testado. Com um arquivo `boot-menu` no lugar dele, aparece um menu com os dois.

## Onde fica cada coisa

O código parte do ZyperOS, no commit `4774c1c`, e por isso o repositório ainda traz arquivos dos outros portáteis que ele atende. **Este projeto não desenvolve nem testa nada para eles.** O que é do RP5:

| Pasta | Conteúdo |
|---|---|
| [`plastron/buildroot/board/rp5/`](plastron/buildroot/board/rp5/README.md) | Kernel, início e sistema, com o diário técnico do port (em inglês) |
| [`sd/rp5/`](sd/rp5) | Configuração do aparelho e do PortMaster |
| [`src/device/`](src/device) | Arquivos `rp5_*`: botões, tela e volume no menu |
| [`diatom/port/rp5.c`](diatom/port/rp5.c) | Tela, som e controles durante os jogos |

## Créditos

- **[ZyperOS](https://github.com/tarikbc/ZyperOS)**, de Tarik Caramanico: o sistema que este projeto porta. Para qualquer outro portátil, use o projeto oficial, em [zyperos.com](https://zyperos.com).
- **[ROCKNIX](https://github.com/ROCKNIX/distribution)**: a configuração do kernel, os patches e a descrição do hardware do RP5.
- **[plastron](https://github.com/ericreinsmidt/plastron)** e **[Diatom](https://github.com/ericreinsmidt/diatom)**, de Eric Reinsmidt: a base do sistema e do programa que roda os jogos.
- **[PortMaster](https://portmaster.games)**: os ports.

As demais licenças e avisos estão em [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md).

## Licença e nome

O código está sob a [GPL-3.0](LICENSE), com os termos adicionais do [NOTICE](NOTICE). O nome ZyperOS, o mascote Zyper e o logotipo pertencem ao projeto original ([política de marcas](TRADEMARK.md)); aqui o nome serve só para dizer o que está sendo portado.

Este projeto não tem ligação com a Retroid.

## In English

**An independent project that ports [ZyperOS](https://github.com/tarikbc/ZyperOS) to the Retroid Pocket 5, and to that handheld alone.** It is not the official ZyperOS, and the ZyperOS project does not make, endorse or support it: please report problems [here](https://github.com/LucasOMz/ZyperOS-Retroid-Pocket-5/issues), not there.

It is in development and was tried on one unit; versions to download are in [Releases](https://github.com/LucasOMz/ZyperOS-Retroid-Pocket-5/releases). The screen, controls, sound, Wi-Fi, USB file transfer, Bluetooth headphones, PortMaster, GameCube, PlayStation 2 and Steam work. Vulkan in every emulator that has it, and the remaining consoles, are built and not yet tried on the unit. The technical log is in [plastron/buildroot/board/rp5/README.md](plastron/buildroot/board/rp5/README.md).

The code starts from ZyperOS's commit `4774c1c` and still carries files for its other handhelds, which this project neither develops nor tests. For any other handheld, use the [official ZyperOS](https://zyperos.com).
