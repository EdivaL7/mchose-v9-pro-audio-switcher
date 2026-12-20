MCHOSE V9 PRO Auto Switch

Alternância automática da saída de áudio padrão do Windows para o headset MCHOSE V9 PRO, escrita em C++ nativo (Win32 API) para rodar em segundo plano com consumo mínimo de recursos (~1,5 MB de RAM).

Download direto

Você pode baixar a versão pronta para uso diretamente pelo repositório:

Releases (recomendado): Baixar a última versão (mchose_audio.exe)

GitHub Actions (builds mais recentes): aba Actions → último build verde → Artifacts → mchose-audio-exe

Como funciona

O programa consulta periodicamente o estado real do headset diretamente pelo receptor USB (VID_291D&PID_385D, interface MI_00 / col05) via HID e altera a saída de áudio padrão do Windows nos três papéis (Console, Multimedia e Communications):

Headset ligado (0x02, 0x03 ou 0x04) → Alto-falantes (MCHOSE V9 PRO)

Headset desligado / standby (0x1A), sem resposta ou receptor desconectado → Alto-falantes (High Definition Audio Device)

Erro ou estado desconhecido → mantém a saída atual sem alterações.

Características

Somente leitura no HID: não altera firmware, EQ, volume, RGB, microfone, Registro do Windows ou drivers.

Leve e silencioso: executável nativo compilado com /SUBSYSTEM:WINDOWS (sem janela de console e sem runtime do PowerShell/.NET).

Instância única: usa um Mutex (Local\MCHOSE_V9Pro_AudioAuto_Mutex) para impedir que duas cópias rodem ao mesmo tempo.

Debounce e retry: exige 2 leituras consecutivas iguais (a cada 2 segundos) antes de trocar e aplica novas tentativas com espera progressiva (10 s e 30 s, até 3 tentativas).

Sem privilégios de administrador: funciona com a conta padrão do usuário.

Consumo de recursos

Versão

Memória RAM (Working Set)

CPU em repouso

Script PowerShell (.ps1)

~35–70 MB

~0% (picos < 1%)

Executável C++ (mchose_audio.exe)

~1,5 MB

~0%

Requisitos

Windows 11 (ou Windows 10 x64)

Receptor USB do MCHOSE V9 PRO (291D:385D) conectado

O M HUB deve permanecer fechado (para evitar conflito na leitura HID)

Nomes exatos dos dispositivos de saída configurados no código:

Alto-falantes (MCHOSE V9 PRO)

Alto-falantes (High Definition Audio Device)

Se os nomes no seu Windows estiverem diferentes, ajuste as constantes kHeadsetName e kSpeakerName no início do mchose_audio.cpp e recompile.

Como usar

Baixe o mchose_audio.exe na seção de Download direto acima.

Mova o executável para uma pasta fixa (exemplo: C:\Scripts\MchoseAudio\mchose_audio.exe).

Execute o arquivo com um duplo clique.

Ele roda sem abrir janela. Para confirmar que está ativo, abra o Gerenciador de Tarefas (Ctrl + Shift + Esc) → Detalhes e procure por mchose_audio.exe.

Iniciar automaticamente com o Windows

Pressione Win + R, digite shell:startup e pressione Enter.

Crie um atalho do mchose_audio.exe dentro dessa pasta.

Para encerrar manualmente, finalize o processo mchose_audio.exe no Gerenciador de Tarefas.

Compilação

Automática via GitHub Actions

O repositório já inclui o workflow .github/workflows/build.yml. A cada push na branch main (ou disparo manual na aba Actions), o executável é compilado em um runner windows-latest com MSVC e disponibilizado em Artifacts como mchose-audio-exe.

Local (MSVC — x64 Native Tools Command Prompt)

cl /O2 /EHsc /nologo /DUNICODE /D_UNICODE mchose_audio.cpp /Fe:mchose_audio.exe /link /SUBSYSTEM:WINDOWS setupapi.lib hid.lib ole32.lib uuid.lib user32.lib


Local (MinGW-w64 / g++)

g++ -O2 -municode -mwindows mchose_audio.cpp -o mchose_audio.exe -lsetupapi -lhid -lole32 -luuid


Estrutura do repositório

mchose_audio.cpp — código-fonte completo em C++ (Win32 API + HID + Core Audio COM / IPolicyConfig)

.github/workflows/build.yml — workflow de compilação automática no GitHub Actions

README.md — documentação do projeto

Créditos

Desenvolvido e mantido por Edival Ventura (@EdivalL7).

Licença

Este projeto está licenciado sob a licença MIT — sinta-se à vontade para usar, modificar e distribuir.
