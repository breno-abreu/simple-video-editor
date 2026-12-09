# Simple Video Editor — regras do projeto

- Idioma: responder e escrever textos da interface em português do Brasil. O README fica em inglês.
- Base: o visual, o funcionamento e a UX seguem o Simple Recorder (`../simple-recorder`). Ao criar algo novo, reaproveitar os padrões de lá (paleta, modais, toasts, barra superior, atalhos, fluxo de nome do projeto).
- **Release sempre atualizada:** depois de QUALQUER alteração no código ou nos assets:
  1. aumentar a versão em `CMakeLists.txt` (`project(... VERSION x.y.z ...)`): patch para correções, minor para recursos novos;
  2. rodar `build.bat`. O build copia sozinho o executável para `release/SimpleVideoEditor.exe`;
  3. conferir se o build terminou sem erros antes de dizer que a tarefa acabou.
- O `.exe` é um arquivo único: fontes e ícones embutidos via `src/app.rc.in`, runtime estático e FFmpeg estático (vcpkg, triplet `x64-windows-static`). A primeira compilação do FFmpeg demora bastante; depois fica no cache do vcpkg.
- Ícone do app: o desenho fica em `assets/icon/app-icon.svg` (preto e branco: fundo preto, tela com "play", linha do tempo e cursor em branco). Se mudar o desenho, atualize também `assets/icon/make_icon.ps1` e rode-o para gerar de novo o `app.ico`.
- Tema: só o tema claro. Cores sempre pela paleta `C::` em `src/App.cpp`, nunca `IM_COL32` fixo na interface.
- Preferências globais ficam em `%APPDATA%\SimpleVideoEditor\settings.ini`.
- Escopo: uma faixa de vídeo e uma de áudio. Áudio: só volume (com medidor e CLIP). Vídeo: exposição, contraste, sombras, realces e rotação. Exportação: só MP4 (H.264 + AAC) e sem perdas (FFV1 + FLAC em MKV), sempre na resolução original. Não acrescentar efeitos, transições ou mais faixas sem o usuário pedir.
- Tempo da linha do tempo em ticks de 1/48000 s (`kSampleRate`). Os ajustes de cor usam o mesmo código (`src/Image.h`) na pré-visualização e na exportação, para o arquivo sair igual ao que se vê.
