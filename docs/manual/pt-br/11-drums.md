# 11. Bateria eletrônica

A bateria eletrônica toca um ritmo de bateria para você estudar ou improvisar junto: 100 ritmos internos em oito
estilos, e até 20 ritmos seus. Ela pode ter o seu próprio andamento ou seguir o andamento dos seus efeitos.

## A bateria eletrônica

![A bateria eletrônica, tocando](../images/11_drums.png)

Aperte **DRUM** para abri-la, ou toque em `Drums` em [`Utilities`](01-getting-around.md#utilities), no menu. A barra superior mostra **‹**, `Drums` e
`They keep playing when you leave` e, à direita, uma chave, `Follow the preset tempo`, com `Off` ou `On`
([abaixo](#seguindo-o-andamento-dos-efeitos)).

À esquerda, duas listas: os estilos (`Rock`, `Blues`, `Funk`, `Jazz`, `Pop`, `Electronic`, `World`, `Metronome` e
`My rhythms`) e os ritmos do estilo mostrado. O estilo e o ritmo escolhidos ficam âmbar; o ritmo fica verde enquanto
toca. À direita, o botão de começar / parar (âmbar com ▶ quando a bateria está parada, verde com ■ enquanto ela toca),
com `Stopped` ou `Playing` embaixo, e quatro pontos que acendem com os tempos do compasso, o primeiro em verde.

Os cartões dos knobs: `Style` (no canto, o número do ritmo entre os 100: `Rhythm 1`), `Tempo` (40 a 300 `BPM`) e
`Volume` (0 a 100).

A bateria continua tocando quando você sai da tela, e o som dela vai para as duas saídas. A pedaleira lembra o ritmo,
o andamento, o volume e se a bateria segue o andamento dos efeitos, também depois de reiniciar. O cartão dela em
`Utilities` diz `Playing` ou `Stopped`.

| Controle | O que faz |
|---|---|
| **knob MENU**: girar | O próximo ritmo ou o anterior (no fim de um estilo, continua no estilo seguinte). |
| **knob MENU**: apertar, **DRUM** | Começar ou parar a bateria. |
| **knob 1** | O estilo. |
| **knob 2** | O andamento, de 40 a 300 BPM. Enquanto a bateria segue o andamento dos efeitos, ele muda, em vez disso, o andamento dos efeitos ([abaixo](#seguindo-o-andamento-dos-efeitos)). |
| **knob 3** | O volume, de 0 a 100. |
| **CTRL** | Fazer a bateria seguir ou não o andamento dos efeitos. |
| **EFX** | A cadeia ([A cadeia](04-chain.md#a-tela-da-cadeia)); a bateria continua tocando. **EXIT** a partir dela vai para a tela inicial. |
| **EXIT** ou **‹** | Voltar. A bateria continua tocando. |
| Tocar em um estilo ou um ritmo | Escolher o estilo ou o ritmo. |
| Arrastar uma lista para cima ou para baixo | Rolar a lista. |
| Tocar no botão redondo | Começar ou parar a bateria. |
| Tocar na chave da barra superior, ou no cartão `Tempo` | Fazer a bateria seguir ou não o andamento dos efeitos. |
| Arrastar `Style`, `Tempo` ou `Volume` para o lado | Mudar o valor. |
| Outros botões, footswitches | Como em todas as telas ([O que os botões fazem em cada tela](01-getting-around.md#o-que-os-botões-fazem-em-cada-tela)). |

### Seguindo o andamento dos efeitos

![A bateria seguindo o andamento do preset](../images/11_drums_follow.png)

Com a chave ligada (`Follow the preset tempo` `On`), a bateria toca no mesmo andamento dos seus delays e dos outros
efeitos que seguem o andamento: o `BPM` do preset, qualquer tap tempo ou clock MIDI, ou o andamento global quando ele
está ligado (Settings › `Presets` › `Global tempo`, veja [`Presets`](12-global.md#presets)); a chave passa então a
mostrar `Follow the global tempo`. Troque de preset e a bateria segue o novo andamento. O cartão `Tempo` mostra
`Preset` (ou `Global`) no canto, e o **knob 2** muda o andamento do preset (ou o andamento global), para tudo
continuar no mesmo andamento. Mudar o andamento do preset é mudar o preset: salve para não perder a mudança
([A tela de salvar](03-saving.md#a-tela-de-salvar)).

Com a chave desligada, a bateria fica com o seu próprio andamento, ajustado com o **knob 2**.

O looper pode fechar os loops no tempo da bateria: veja [Sync](10-looper.md#sync).

### Meus ritmos

![Meus ritmos, ainda sem nada importado](../images/11_drums_my_rhythms.png)

`My rhythms`, o último estilo, tem 20 lugares para os seus próprios ritmos. Você os cria a partir de arquivos MIDI de
bateria com o app waveod Studio no computador, que os carrega na pedaleira. Cada lugar mostra o número dele e o nome
do ritmo, ou `(empty)`. A linha abaixo do título diz `Your own rhythms`, e uma linha abaixo das listas lembra
que `Empty places are skipped. Add rhythms from MIDI files with waveod Studio.`

- Escolha um dos seus ritmos e ele toca no lugar do ritmo interno. O cartão `Style` mostra então o lugar dele no
  canto (`M3`).
- Se o arquivo MIDI tinha um andamento, a bateria passa a usá-lo (a não ser que ela siga o andamento dos efeitos).
- Um ritmo marcado com `Once` toca uma vez e para, em vez de se repetir.
- Girar o **knob MENU** pula os lugares vazios, e tocar em um deles não faz nada.
- Enquanto nenhum ritmo foi importado, o ritmo interno que você tinha continua tocando.

### A bateria pelos footswitches

Três ações de footswitch funcionam em qualquer tela ([Funções](07-controls.md#funções) explica como atribuir uma
delas a um footswitch):

- `Drums`: começar ou parar a bateria (a mensagem diz `Drums on` ou `Drums stopped`).
- `Rhythm +` e `Rhythm −`: o próximo ritmo ou o anterior; uma mensagem mostra o nome dele. Em `My rhythms`, elas
  passam pelos seus próprios ritmos.

### Como tocar junto com a bateria

1. Aperte **DRUM**.
2. Gire o **knob 1** para escolher um estilo, e o **knob MENU** para escolher um ritmo.
3. Aperte o **knob MENU** para começar.
4. Ajuste o andamento com o **knob 2** (ou aperte **CTRL** para seguir o andamento do seu preset) e o volume com o
   **knob 3**.
5. Aperte **EXIT** e toque. Para parar, aperte **DRUM** duas vezes (a primeira vez abre a bateria eletrônica).
