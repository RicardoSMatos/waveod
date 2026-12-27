# 8. Moduladores

Um modulador gira knobs por você. Cada preset tem quatro, numerados de 1 a 4, e cada um pode mover quantos knobs
quiser dos blocos do preset: uma varredura lenta num filtro, um tremolo num bloco de volume, um padrão de passos, ou
um swell quando você pisa num footswitch. Para os detalhes técnicos, veja
[a referência dos moduladores](../../modulators.md).

## Os quatro tipos

| Tipo | O que faz |
|---|---|
| `LFO` | Uma onda que se repete sozinha: senoidal, triangular, quadrada, dente de serra ou aleatória. |
| `Envelope` | Segue a força com que você toca: sobe quando você toca mais forte, desce conforme a nota morre. |
| `Sequence` | Até 16 passos, um depois do outro, como um sequenciador de passos. |
| `ADSR` | Uma forma que toca quando você pisa num footswitch, manda um CC MIDI ou palheta uma nota: sobe, cai até um nível, fica nele enquanto você segura e depois vai sumindo. |

Um modulador em `Off` não move nada.

Os moduladores fazem parte do preset: você ouve uma mudança na hora, o botão de salvar fica âmbar, e **SAVE** guarda
a mudança com o preset. Eles recomeçam do início toda vez que o preset carrega. Um knob que um modulador move guarda
o seu próprio valor no preset, então salvar nunca grava "onde quer que o modulador estivesse naquela hora". Na tela
do bloco, o cartão do knob mostra o valor em movimento e diz o nome do modulador no canto superior direito
(`MOD 1`); veja [O que move um knob](05-editing-blocks.md#o-que-move-um-knob).

## Abrindo os moduladores

Você chega aos moduladores pelo mapa dos footswitches (**CTRL** numa tela inicial; veja
[O mapa dos footswitches](07-controls.md#o-mapa-dos-footswitches)):

- toque no botão `Modulators` na parte de baixo do mapa, ou deslize o mapa para a esquerda: abre a visão geral dos
  quatro;
- na visualização em lista do mapa ([A visualização em lista](07-controls.md#a-visualização-em-lista)), o grupo `Modulators`
  tem uma linha para cada um (`MOD 1` a `MOD 4`, com o tipo dele): uma linha abre direto a tela desse modulador, e
  **EXIT** ali volta para a lista.

O mapa dos footswitches aberto a partir dos ajustes (Settings) mostra as ações de todos os presets, que não têm
moduladores.

## A visão geral

![A visão geral dos moduladores: um LFO, um envelope, uma sequência e um ADSR](../images/08_overview.png)

A barra superior diz `Modulators` e `Things that move knobs by themselves · this preset`. Cada modulador tem um
cartão:

- o número dele (âmbar quando está ligado, cinza quando está em `Off`) e o tipo;
- à direita, em resumo, como ele está ajustado: a forma e a velocidade de um LFO (`Sine · 1.00 Hz`),
  `Follows your playing` para um envelope, os passos e a velocidade de uma sequência (`8 steps · 1.00 Hz`) e, para
  um ADSR, o que o dispara (`Starts with Switch A`, `+1` e assim por diante quando há mais) ou, quando nada o
  dispara, o modo dele;
- um pequeno desenho dele funcionando;
- embaixo, o primeiro knob que ele move (`Moves Room Mix`, `+1` e assim por diante quando há mais), ou `–` quando
  não move nenhum.

| Controle | O que faz |
|---|---|
| **knob MENU**: girar | Mover o anel branco para um cartão. |
| **knob MENU**: apertar | Abrir esse modulador. |
| **EFX** | Mover o anel branco para o próximo cartão. |
| Tocar em um cartão | Abrir esse modulador. |
| **EXIT**, **‹** ou **CTRL** | Voltar ao mapa dos footswitches. |
| **knobs 1, 2, 3** | Nada. |
| Outros botões, footswitches | Como em todas as telas ([O que os botões fazem em cada tela](01-getting-around.md#o-que-os-botões-fazem-em-cada-tela)). |

## A tela de um modulador

![O modulador 1 como LFO, movendo o Mix do reverb](../images/08_lfo.png)

Um modulador de cada vez, de cima para baixo:

- a barra superior: `Modulator 1` e, abaixo, o primeiro knob que ele move (`Moves Room Mix`). Os números `1` a `4`
  à direita mostram os outros moduladores (cinza quando estão em `Off`); toque em um para vê-lo;
- os tipos, `Off`, `LFO`, `Envelope`, `Sequence` e `ADSR`, com o que está em uso destacado. Toque em um para mudar o
  tipo;
- o desenho do que o modulador está fazendo, com uma linha de texto acima e, à direita, o valor atual dele em % (não
  num ADSR). Um modulador em `Off` diz `Off · choose a type above`;
- a fileira do que ele move: `Moves`, uma pílula para cada knob (o bloco, o knob e os dois valores dele, como
  `Room Mix 10 » 50`), e **+** para acrescentar um. Um ADSR também tem `Starts with` e uma pílula para cada coisa que
  o dispara, antes deles. Quando a fileira é mais comprida que a tela, arraste-a para o lado;
- os ajustes nos cartões dos knobs, três de cada vez: os **knobs 1, 2, 3** giram esses ajustes. Um tipo com mais
  ajustes tem mais linhas de cartões: a sequência, uma segunda linha atrás do botão `1/2` na ponta direita da
  fileira; o ADSR, a próxima linha como cartões pequenos sobre os cartões dos knobs.

Um modulador novo está em `Off`: escolha um tipo para ele começar a funcionar. Ele começa com os ajustes padrão desse
tipo, e escolher `Off` de novo e depois um tipo o faz começar do zero.

O **knob MENU** leva o anel branco por tudo, em ordem: os tipos, o desenho (LFO), cada linha de ajustes, os passos
(sequência), as pílulas e os dois **+**. O que apertar faz depende de onde o anel está:

| Controle | O que faz |
|---|---|
| **knob MENU**: girar | Mover o anel branco. |
| **knob MENU**: apertar | Nos tipos: o próximo tipo (depois de `ADSR` vem `Off`). No desenho do LFO: a próxima forma. Numa linha de ajustes de uma sequência ou de um ADSR: a próxima linha (a linha abaixo do título diz `Next row · push MENU`). Num passo: esse passo 5 % mais alto. Numa pílula: abrir a pílula na tela própria dela ([abaixo](#fazendo-um-modulador-mover-um-knob), ou [O que uma ação faz](07-controls.md#o-que-uma-ação-faz) para a ação de um footswitch). No **+** depois de `Moves`: fazer o modulador mover um knob. No **+** depois de `Starts with`: esperar um footswitch ou um CC MIDI que o dispare (aperte de novo para parar de esperar). |
| **knob MENU**: segurar | Numa pílula: remover a pílula ([Removendo um knob ou um gatilho](#removendo-um-knob-ou-um-gatilho)). |
| **knobs 1, 2, 3** | Os ajustes dos três cartões acima deles, onde quer que esteja o anel branco. Um cartão cinza não faz nada (`Rate` enquanto `Follows the tempo` não é `No`). |
| **EFX** | O próximo modulador. |
| Tocar em um tipo | Mudar para esse tipo. |
| Tocar em `1` a `4` na barra superior | Esse modulador. |
| Tocar no desenho | LFO: a próxima forma. Sequência: levar o passo que está sob o dedo até essa altura (arraste ao longo do desenho para desenhar vários). ADSR: fazer o ADSR tocar uma vez, como faria um toque num footswitch ([ADSR](#adsr)). |
| Tocar em uma pílula | Pôr o anel branco na pílula. Tocar de novo: o mesmo que apertar o **knob MENU**. |
| Segurar uma pílula | Remover a pílula: uma barra cresce ao longo da parte de baixo dela, e quando ela se completa a pílula some. Tire o dedo antes para manter a pílula. |
| Arrastar uma pílula para o lado | Um footswitch que dispara um ADSR: mudar como ele dispara ([Disparando um ADSR](#disparando-um-adsr)). Qualquer outra pílula: rolar a fileira. |
| Tocar em **+** | Na hora, como apertar o **knob MENU** com o anel nele. |
| Tocar em um cartão de knob | Pôr o anel branco nessa linha de ajustes. Tocar de novo: o próximo valor do cartão. |
| Arrastar um cartão de knob para o lado | Mudar o valor do cartão, como o knob dele faz. |
| Deslizar um cartão de knob para cima ou para baixo | A próxima linha de ajustes ou a anterior. |
| Tocar em `1/2` (sequência) ou em um cartão pequeno (ADSR) | Mostrar essa linha nos cartões dos knobs. |
| **EXIT**, **‹** ou **CTRL** | Voltar à visão geral, ou à lista do mapa dos footswitches se você veio de lá. |
| Outros botões, footswitches | Como em todas as telas ([O que os botões fazem em cada tela](01-getting-around.md#o-que-os-botões-fazem-em-cada-tela)). Enquanto a tela espera um gatilho, o próximo footswitch em que você pisar é usado para isso e não faz mais nada. |

### LFO

O LFO é o que aparece acima. O desenho mostra dois ciclos da onda dele com um ponto correndo por ela, e uma pequena
marca onde ela começa quando `Starts at` não é `0%`. As formas aleatórias mostram, em vez disso, o que o LFO fez nos
últimos segundos. O texto acima do desenho dá o nome da forma e diz `tap the wave for another shape`.

| Ajuste | O que faz |
|---|---|
| Forma (toque no desenho) | `Sine`, `Triangle`, `Square`, `Saw up`, `Saw down`, `Random` (um valor novo a cada ciclo), `Smooth random` (desliza até um valor novo a cada ciclo). |
| `Rate` | A velocidade: `0.05 Hz` a `20.00 Hz`. Fica cinza, mostrando a figura rítmica, enquanto `Follows the tempo` não é `No`. |
| `Follows the tempo` | `No`, ou um ciclo por figura rítmica no andamento do preset: `1/1` a `1/16` (`D` = pontuada, `T` = tercina). |
| `Starts at` | Em que ponto do ciclo a onda começa quando o preset carrega: `0%` a `95%`. |

### Envelope

![O modulador 1 como envelope, depois de três notas](../images/08_env.png)

O envelope segue o nível da sua guitarra onde ela entra na cadeia. O desenho mostra os últimos segundos dele, e o
texto acima diz `Rises when you play harder`. Sem a guitarra tocando, ele fica em `0%`.

| Ajuste | O que faz |
|---|---|
| `Sensitivity` | Mais sensibilidade faz o envelope chegar ao topo tocando mais de leve: `-20 dB` a `+40 dB`. |
| `Attack` | A rapidez com que ele sobe: `1 ms` a `2.00 s`. |
| `Release` | A rapidez com que ele volta a descer: `10 ms` a `5.00 s`. |

### Sequência

![O modulador 1 como sequência de 8 passos, com um pouco de deslize](../images/08_seq.png)

A sequência toca os passos um depois do outro e recomeça. O desenho tem uma barra por passo: o passo que está
tocando fica âmbar, e linhas finas mostram o deslize até cada passo. O texto acima dele diz qual passo está tocando
(`Step 3 of 8 · drag to draw`). Toque ou arraste no desenho para ajustar os passos com o dedo.

Com o anel branco num passo, o passo ganha um anel branco no desenho, o texto acima dá o valor dele
(`Step 3 · 28%`), e a segunda linha de ajustes mostra esse passo no cartão do meio.

| Ajuste | O que faz |
|---|---|
| `Rate` | Passos por segundo: `0.05 Hz` a `20.00 Hz`. Fica cinza enquanto `Follows the tempo` não é `No`. |
| `Steps` | Quantos passos: `1` a `16`. |
| `Glide` | `0%` pula de passo em passo; mais faz deslizar até cada passo, até `100%`. |
| `Follows the tempo` (segunda linha) | `No`, ou um passo por figura rítmica no andamento do preset, como no LFO. |
| `Step 1`, `Step 2`... (segunda linha) | O valor do último passo escolhido com o anel branco: `0%` a `100%`. |

### ADSR

![O modulador 1 como ADSR no modo Latch, disparado por A e segurado na sustentação](../images/08_adsr.png)

O ADSR fica em 0 até alguma coisa dispará-lo. Aí ele sobe até o topo (`Attack`), cai até o nível de `Sustain`
(`Decay`), fica ali e volta a 0 (`Release`). O desenho mostra a forma, cada parte tão larga quanto o tempo dela, e um
ponto onde ele está agora. Toque no desenho para experimentar sem footswitch.

Os ajustes dele ocupam quatro linhas (a quarta só nos modos `One shot` e `Pick`): os **knobs 1, 2, 3** giram a linha que está
nos cartões dos knobs, e a próxima linha aparece acima deles em cartões pequenos.

| Ajuste | O que faz |
|---|---|
| `Attack`, `Decay`, `Release` | Os tempos das três rampas: `0 ms` a `10.00 s`. |
| `Sustain` | O nível em que ele fica: `0%` a `100%`. |
| `Mode` | `While held`: fica na sustentação enquanto o gatilho o segura (um footswitch com o pé em cima, um CC MIDI em 64 ou mais) e vai sumindo quando você solta; um toque faz a forma inteira tocar uma vez. `Latch`: uma pisada dispara o ADSR e ele fica na sustentação; a pisada seguinte o deixa sumir. `One shot`: cada pisada faz a forma inteira tocar, não importa quanto tempo você segure. `Pick`: como o `One shot`, mas cada nota palhetada na guitarra faz a forma tocar (footswitches e CCs MIDI continuam disparando também). |
| `Pressed again` | Quando ele é disparado de novo enquanto toca: `From here` (sobe de onde está, sem salto) ou `From 0`. |
| `Attack curve`, `Decay curve`, `Release curve` | `Straight`, ou `-100` (começa devagar) a `+100` (começa rápido). |
| `Hold time` | `One shot` e `Pick`: quanto tempo ele fica na sustentação, `0 ms` a `10.00 s`. |
| `Pick level` | Só no modo `Pick`: a força que uma palhetada precisa ter para disparar, `-60 dB` a `0 dB`. Deixe acima do ruído e abaixo da sua nota mais fraca. |

Um toque é um acionamento que não segura o ADSR: um toque no desenho, um footswitch em `press` ou `long press`, a
chave da ponta, um footswitch externo. No modo `While held`, um toque faz a forma inteira tocar uma vez, ficando na
sustentação pelo `Hold time` do modo `One shot`; no modo `Latch`, ele dispara o ADSR ou o deixa sumir.

## Disparando um ADSR

![Esperando um footswitch para disparar o ADSR](../images/08_learn.png)

O que dispara um ADSR é o **gatilho** dele: as pílulas depois de `Starts with`. Um ADSR pode ter vários. Cada pílula
diz o que o dispara e como:

- `Switch A while held · Stomp`: o footswitch **A** no modo Stomp, segurando o ADSR enquanto o seu pé está em cima.
  Um gatilho em **A**–**D**, **BANK −** ou **BANK +** funciona no modo dos footswitches em que a pedaleira estava
  quando você o criou. Arraste a pílula para o lado para `press` ou `long press` (um toque, quando você pisa no
  footswitch ou quando o segura), e depois `while held` de novo.
- `Toe switch`, e `External 1` ou `External 2`, os footswitches externos (Settings › `Pedals` › `Pedal 2 jack`, veja
  [Footswitches externos](07-controls.md#footswitches-externos)): um toque, em todos os modos;
- `MIDI CC 80`: um control change MIDI, em todos os modos. Ele segura o ADSR a partir do valor 64.

Um pedal de expressão não dispara um ADSR (`A pedal can't start an ADSR`). Um gatilho que já existe não é criado duas
vezes (`It starts it already`).

Um gatilho é uma ação de `Press` do footswitch (ou da chave da ponta, de um footswitch externo, de um CC MIDI),
acrescentada do jeito que o **+** acrescenta uma na tela do footswitch
([Adicionando e removendo ações](07-controls.md#adicionando-e-removendo-ações)): sem perguntar, ao lado do que o
footswitch já faz nesse modo. No modo Stomp, **A** continua ligando e desligando o bloco dele, e agora também
dispara o ADSR. Quando essa pisada usava as ações de todos os presets (no modo Presets, **A** carrega o preset A; a
chave da ponta alterna o pedal 1), elas são copiadas para o preset antes, então a tela do footswitch mostra a linha
`Press` como `This preset` daí em diante, mesmo depois que você remove o gatilho. Um footswitch que segura um ADSR
(`while held`) não tem ações de segurar nesse modo. Um gatilho em `long press` passa para a linha `Hold` do
footswitch e, neste preset, toma o lugar do que segurar o footswitch faz em todos os presets (no modo Presets,
carregar o preset A).

No modo Presets, o footswitch do preset que está tocando dispara o ADSR, não carrega nada e continua fazendo o que a
`Preset key` do mapa faz (veja [Pares e a tecla do preset](07-controls.md#pares-e-a-tecla-do-preset)). Os outros
footswitches carregam os presets deles, e um preset novo traz os seus próprios moduladores: o gatilho fica para trás,
com o preset que você deixou.

### Como disparar um ADSR com um footswitch

1. Escolha o modo dos footswitches em que você vai tocar: um gatilho em **A**–**D**, **BANK −** ou **BANK +** só
   funciona no modo em que foi criado.
2. Abra o modulador e escolha `ADSR`.
3. Gire o **knob MENU** até o **+** depois de `Starts with` e aperte, ou toque no **+**. O **+** vira `Waiting...` e
   uma mensagem diz `Step on a footswitch or send a MIDI CC`.
4. Pise num footswitch, pise na chave da ponta ou mande um CC MIDI. Uma pílula aparece depois de `Starts with`.
   (Aperte o **knob MENU** ou toque em `Waiting...` de novo para parar de esperar.)
5. Escolha o `Mode`: `While held`, `Latch` ou `One shot`.
6. Faça o ADSR mover um knob ([abaixo](#fazendo-um-modulador-mover-um-knob)) e salve o preset.

A ação de um footswitch também pode disparar um ADSR: na tela do footswitch, adicione uma ação e escolha
`Modulators`, depois `MOD 1` a `MOD 4` (veja [Moduladores](07-controls.md#moduladores)). Um modulador que está em
`Off` vira um ADSR (`Modulator 1 is now an ADSR`). Um de outro tipo não muda, e a pedaleira avisa
(`Modulator 1 is not an ADSR: it won't trigger`): mude o tipo dele para `ADSR`. O mapa dos footswitches marca um
gatilho assim com `Not an ADSR`, e marca do mesmo jeito os gatilhos de um ADSR cujo tipo você mudou. Só as ações de
um preset podem disparar um modulador.

## Fazendo um modulador mover um knob

![O que o modulador 1 move: o Mix do reverb, de 10 a 50](../images/08_link.png)

O **+** depois de `Moves` abre a tela de o que uma ação faz
([O que uma ação faz](07-controls.md#o-que-uma-ação-faz) descreve essa tela), para o modulador: a barra superior diz
`Modulator 1`, e só os blocos da cadeia aparecem como opção, numa linha de retângulos. Toque num bloco, toque em
`Knob` e escolha o knob no painel `Choose a knob`. Os cartões dos knobs então mostram:

- `MOD 0 %`: o valor do knob quando o modulador está no ponto mais baixo;
- `MOD 100 %`: o valor dele quando o modulador está no ponto mais alto;
- `Curve`: como ele se move entre os dois, `Linear`, `Slow` (pouco perto de baixo, mais perto do alto) ou `Fast` (o
  contrário).

Por exemplo, `MOD 0 %` = 0 e `MOD 100 %` = 100 no volume de um bloco de volume fazem um tremolo profundo; 60 e 100
fazem um suave. Um knob com poucas posições (uma chave, uma lista de opções) pula entre elas.

| Controle | O que faz |
|---|---|
| **knob MENU**: girar | Mover o anel branco para a linha `Knob` do próximo bloco ou do anterior. |
| **knob MENU**: apertar | Abrir `Choose a knob`. No painel: escolher o knob que está no anel. |
| **knob MENU**: segurar | Parar de mover este knob (`Knob removed`) e voltar. |
| **knob 1** | `MOD 0 %`. |
| **knob 2** | `MOD 100 %`. |
| **knob 3** | `Curve`. |
| Tocar no retângulo de um bloco | Mostrar o cartão desse bloco. Um ponto âmbar marca o bloco que o modulador move. |
| Tocar em `Knob` | Abrir `Choose a knob`. |
| Arrastar um cartão de knob para o lado | Mudar o valor do cartão. Tocar em `Curve`: a próxima curva. |
| **EXIT** ou **‹** | Voltar ao modulador. Uma pílula nova sem knob escolhido é descartada. |
| **CTRL** | Nada. |
| Outros botões, footswitches | Como em todas as telas ([O que os botões fazem em cada tela](01-getting-around.md#o-que-os-botões-fazem-em-cada-tela)). |

O knob então aparece como uma pílula depois de `Moves` na tela do modulador, como `Room Mix 10 » 50` (com `slow` ou
`fast` depois quando a curva não é linear). Um modulador pode mover muitos knobs, e vários moduladores podem mover
knobs diferentes do mesmo preset. Um modulador só é ajustado para mover um knob a partir da tela dele: a tela que
atribui um pedal ou um footswitch a um knob não oferece os moduladores.

Um knob que um modulador move segue só o modulador: um pedal ou um footswitch que move o mesmo knob não é ouvido. Dê
cada knob a um modulador só, e não também a um pedal.

### Como fazer um modulador mover um knob

1. Abra o modulador e escolha o tipo dele.
2. Gire o **knob MENU** até o **+** depois de `Moves` e aperte, ou toque no **+**.
3. Toque no bloco, depois em `Knob`, e escolha o knob.
4. Ajuste `MOD 0 %` e `MOD 100 %` com o **knob 1** e o **knob 2**, e a `Curve` com o **knob 3**.
5. Aperte **EXIT** e salve o preset.

### Removendo um knob ou um gatilho

Na tela do modulador, ponha o anel branco na pílula e segure o **knob MENU**, ou segure a pílula com o dedo. Na tela
que uma pílula abre, segurar o **knob MENU** faz o mesmo e volta (a linha abaixo do título diz
`Hold MENU to remove it`). A mensagem diz `Knob removed` para um knob e `Trigger removed` para um gatilho.
