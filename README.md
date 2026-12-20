# MCHOSE V9 PRO Auto Switch

[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%20Windows%2011-0078D6?logo=windows)](https://github.com/EdivalL7/MCHOSE-V9-PRO-auto-switch)
[![Language](https://img.shields.io/badge/language-C%2B%2B%20%28Win32%20API%29-00599C?logo=cplusplus)](https://github.com/EdivalL7/MCHOSE-V9-PRO-auto-switch)
[![Build](https://img.shields.io/badge/build-GitHub%20Actions-2088FF?logo=github-actions)](https://github.com/EdivalL7/MCHOSE-V9-PRO-auto-switch/actions)
[![RAM](https://img.shields.io/badge/RAM-~1.5%20MB-2EA043)](#consumo-de-recursos)
[![License](https://img.shields.io/badge/license-MIT-yellow.svg)](#licença)

Alternância automática e silenciosa da saída de áudio padrão do Windows para o headset **MCHOSE V9 PRO**, implementada em **C++ nativo (Win32 API + Core Audio COM)** para substituir o script original em PowerShell com consumo mínimo de recursos.

---

## Sumário

- [Download direto](#download-direto)
- [Como funciona](#como-funciona)
- [Consumo de recursos e comparativo](#consumo-de-recursos-e-comparativo)
- [Requisitos](#requisitos)
- [Como usar](#como-usar)
- [Compilação](#compilação)
- [Estrutura do repositório](#estrutura-do-repositório)
- [Solução de problemas](#solução-de-problemas)
- [Créditos e licença](#créditos-e-licença)

---

## Download direto

| Origem | Onde encontrar | Ideal para |
| :--- | :--- | :--- |
| **Releases** | [Última versão (`mchose_audio.exe`)](https://github.com/EdivalL7/MCHOSE-V9-PRO-auto-switch/releases/latest) | Uso diário estável |
| **GitHub Actions** | **Actions** → último build verde → **Artifacts** → `mchose-audio-exe` | Testar commits recentes |

---

## Como funciona

O executável consulta periodicamente o receptor USB do headset (**`VID_291D&PID_385D`**, interface `MI_00` / `col05`) via HID e atualiza o dispositivo de áudio padrão do Windows nos três papéis (**Console**, **Multimedia** e **Communications**) via `IPolicyConfig`.

```mermaid
flowchart LR
    A[Loop em segundo plano<br/>Intervalo: 2s] --> B[Leitura HID<br/>VID_291D:385D]
    B --> C{Debounce<br/>2 leituras iguais}
    C -->|Ligado: 0x02 / 0x03 / 0x04| D[Alto-falantes<br/>MCHOSE V9 PRO]
    C -->|Desligado / Standby: 0x1A<br/>ou sem receptor| E[Alto-falantes<br/>High Definition Audio Device]
    C -->|Erro / Desconhecido| F[Manter saída atual<br/>Retry: 10s / 30s]
```

### Tabela de estados e ações

| Estado / Leitura HID | Comportamento | Saída de áudio aplicada |
| :--- | :--- | :--- |
| `0x02`, `0x03`, `0x04` | Headset ligado e ativo | `Alto-falantes (MCHOSE V9 PRO)` |
| `0x1A` ou sem resposta / USB desconectado | Headset desligado ou em standby | `Alto-falantes (High Definition Audio Device)` |
| Leitura inválida / erro transitório | Retentativa progressiva (`10 s`, `30 s`, até 3x) | Mantém a saída atual |

### Destaques técnicos

- **Somente leitura no HID:** não altera firmware, EQ, volume, RGB, microfone, Registro ou drivers.
- **Execução invisível:** compilado com `/SUBSYSTEM:WINDOWS` (sem janela de console).
- **Instância única:** protegido por `Mutex` (`Local\MCHOSE_V9Pro_AudioAuto_Mutex`).
- **Sem privilégios elevados:** roda com permissão padrão de usuário.

---

## Consumo de recursos e comparativo

A migração do script PowerShell (`Add-Type` + runtime .NET) para C++ nativo reduziu drasticamente a pegada de memória em segundo plano.

| Critério | PowerShell (`.ps1`) | C++ Nativo (`mchose_audio.exe`) | Ganho |
| :--- | :---: | :---: | :---: |
| **Memória RAM (Working Set)** | ~35–70 MB | **~1,5 MB** | Até **~97% menos RAM** |
| **Runtime / Dependências** | PowerShell + .NET | Win32 API nativa | Sem overhead |
| **Janela em segundo plano** | Requer ocultação | Nativa (`/SUBSYSTEM:WINDOWS`) | Mais limpo |
| **Prevenção de duplicata** | Manual / tarefa | `Mutex` integrado | Nativo |

### Gráfico comparativo de RAM (estimativa em repouso)

```text
PowerShell (.ps1)  [██████████████████████████████] ~35–70 MB
C++ Nativo (.exe)  [█                               ] ~1,5 MB
```

---

## Requisitos

- **Sistema:** Windows 10 x64 ou Windows 11.
- **Hardware:** receptor USB do **MCHOSE V9 PRO** (`291D:385D`) conectado.
- **Software em conflito:** mantenha o **M HUB fechado** durante o uso para evitar disputa no acesso HID.
- **Nomes dos endpoints de áudio** (configurados em `mchose_audio.cpp`):
  - `Alto-falantes (MCHOSE V9 PRO)`
  - `Alto-falantes (High Definition Audio Device)`

> Caso os nomes exibidos no seu Windows sejam diferentes, ajuste `kHeadsetName` e `kSpeakerName` no código-fonte e recompile.

---

## Como usar

1. Baixe o `mchose_audio.exe` em [Releases](https://github.com/EdivalL7/MCHOSE-V9-PRO-auto-switch/releases/latest).
2. Mova-o para uma pasta permanente (ex.: `C:\Scripts\MchoseAudio\mchose_audio.exe`).
3. Feche o **M HUB** e execute o `mchose_audio.exe`.
4. Para verificar se está ativo, abra o **Gerenciador de Tarefas** (`Ctrl + Shift + Esc`) → **Detalhes** → procure por `mchose_audio.exe`.

### Iniciar automaticamente com o Windows

1. Pressione `Win + R`, digite `shell:startup` e pressione **Enter**.
2. Crie um **atalho** apontando para `C:\Scripts\MchoseAudio\mchose_audio.exe`.

Para encerrar manualmente, finalize `mchose_audio.exe` na aba **Detalhes** do Gerenciador de Tarefas.

---

## Compilação

### 1. Automática via GitHub Actions

O workflow `.github/workflows/build.yml` compila automaticamente no runner `windows-latest` com MSVC (`cl.exe`) a cada push na branch `main` (ou via **Run workflow**). O binário é publicado em **Artifacts** como `mchose-audio-exe`.

### 2. Local com MSVC (*x64 Native Tools Command Prompt*)

```cmd
cl /O2 /EHsc /nologo /DUNICODE /D_UNICODE mchose_audio.cpp /Fe:mchose_audio.exe /link /SUBSYSTEM:WINDOWS setupapi.lib hid.lib ole32.lib uuid.lib user32.lib
```

### 3. Local com MinGW-w64 (`g++`)

```cmd
g++ -O2 -municode -mwindows mchose_audio.cpp -o mchose_audio.exe -lsetupapi -lhid -lole32 -luuid
```

---

## Estrutura do repositório

```text
MCHOSE-V9-PRO-auto-switch/
├── .github/
│   └── workflows/
│       └── build.yml       # Pipeline de compilação no Windows runner
├── mchose_audio.cpp        # Código-fonte nativo (HID + Core Audio COM)
└── README.md               # Documentação do projeto
```

---

## Solução de problemas

- **Não alterna o áudio:** confirme se o **M HUB** está fechado e se os nomes dos dispositivos de áudio coincidem com as constantes no `.cpp`.
- **Aviso do SmartScreen / Defender:** binários sem assinatura digital podem exibir aviso na primeira execução; valide o hash/origem na aba **Releases**.
- **Erro `C2061` / `WAVEFORMATEX` ao compilar:** garanta `#include <mmsystem.h>` antes da interface `IPolicyConfig` e evite redefinir `UNICODE`/`_UNICODE` em conflito com `/DUNICODE /D_UNICODE`.

---

## Créditos e licença

- **Autor:** [Edival Ventura (@EdivalL7)](https://github.com/EdivalL7)
- **Licença:** **MIT** — livre para uso, modificação e redistribuição.