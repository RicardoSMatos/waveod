# 9. Afinador

O afinador mostra a nota que você toca e o quanto ela está longe de ficar afinada. Ele lê uma corda por vez, ou as
seis cordas soltas de uma vez quando você toca todas juntas. Enquanto ele está aberto, a saída da pedaleira fica muda
(você pode mudar isso).

## O afinador

![O afinador, tocando um A um pouco alto](../images/09_tuner.png)

Toque uma corda. A tela mostra a nota em letras grandes com a oitava ao lado (aqui `A` `2`) e, abaixo dela, uma escala
de −50 a +50 cents (um cent é um centésimo de semitom) com uma barra, a agulha, onde está a nota: a linha branca alta
no meio marca o ponto afinado. Abaixo da escala, uma linha: a frequência à esquerda (`112.0 Hz`), uma palavra no meio
(`Too low`, `In tune` ou `Too high`) e, à direita, o quanto a nota está fora (`+31 cents`; + quer dizer nota
alta, − nota baixa).

A nota, a agulha, a palavra e os cents ficam verdes quando a nota está a até 3 cents, e continuam verdes até a nota
ficar 6 cents fora (assim a cor não fica piscando no limite); fora disso, ficam âmbar. Sem uma nota clara, a tela
mostra um traço cinza e só a escala.

A linha de baixo mostra a frequência de referência (`A = 440 Hz`), depois `the output is muted` enquanto a saída está
muda, o que um toque na escala faz, e `A to D leave`. As luzes dos footswitches se apagam enquanto o afinador está
aberto.

A barra superior é a mesma das telas iniciais ([A barra superior](01-getting-around.md#a-barra-superior)), então daqui
você pode tocar em **≡**, no botão do modo, no preset, no andamento e no volume, ou no botão de salvar.

| Controle | O que faz |
|---|---|
| Tocar na escala | Alternar entre a agulha e o strobe ([abaixo](#o-strobe)). |
| **A**, **B**, **C**, **D** | Sair do afinador. O footswitch não faz mais nada: o preset continua o mesmo. |
| **EXIT**, **knob MENU**: apertar, **GLOBAL** | Sair do afinador. |
| **EFX** | A cadeia ([A cadeia](04-chain.md#a-tela-da-cadeia)). **EXIT** a partir dela vai para a tela inicial. |
| A barra superior | Como nas telas iniciais ([A barra superior](01-getting-around.md#a-barra-superior)). |
| **BANK −**, **BANK +** | Nada, sozinhos ou juntos. |
| **knobs 1, 2, 3**, **knob MENU**: girar, **CTRL**, **SAVE**, **DRUM**, **EXP**, footswitches externos | Nada enquanto o afinador está aberto. |

Sair leva você de volta à tela de onde você abriu o afinador (a tela inicial, os ajustes...). Se você o abriu pela
tela do menu, sair leva você para a tela inicial.

### O strobe

![O strobe, tocando um A um pouco alto](../images/09_tuner_strobe.png)

O strobe mostra a mesma leitura em duas faixas de listras em movimento, no lugar da escala. As listras correm para a
direita quando a nota está alta e para a esquerda quando está baixa, mais rápido quanto mais longe você estiver. A
faixa de baixo, mais apagada, anda na metade da velocidade, para ajudar nos últimos cents. Quando a nota está
afinada, as listras ficam paradas.

Toque na escala para alternar entre a agulha e o strobe, ou ajuste Settings › `Tuner` › `Tuner view` (`Needle` ou
`Strobe`). A pedaleira lembra a sua escolha.

### As seis cordas de uma vez

![As seis cordas tocadas de uma vez: quatro verdes, o A baixo e o G alto em âmbar](../images/09_tuner_strings.png)

Toque as seis cordas soltas de uma vez e o afinador mostra todas juntas: seis colunas, `E` `A` `D` `G` `B` `E`, cada
uma com uma marca numa escala de −50 cents (embaixo) a +50 cents (em cima), uma linha branca no 0 e os cents abaixo.
Uma corda fica verde quando está a até 3 cents e continua verde até ficar 6 cents fora, como a nota sozinha; fora
disso, fica âmbar. Uma corda que não está soando fica apagada. Esta visualização é para a afinação padrão, em relação
à frequência de referência.

Não há nada para trocar: toque uma corda sozinha e o afinador volta para a visualização de uma nota. Enquanto pelo
menos duas das quatro cordas mais graves ainda estiverem soando, as seis colunas continuam na tela; assim, quando as
cordas param de soar em tempos diferentes, a tela não pula para a nota sozinha e volta. Nesta visualização não há
escala para você tocar com o dedo.

Para usar só o afinador de uma nota, ajuste Settings › `Tuner` › `Six-string view` para `Off` (ou, no waveod Studio,
Global › Tuner › Six-string view): as seis colunas nunca aparecem, não importa o que você toque. Isso serve para
instrumentos e afinações para os quais as seis colunas não foram feitas, como uma guitarra de sete cordas.

### Afinando um contrabaixo

O afinador lê uma nota a partir de 25 Hz, o bastante para o mi grave do baixo (41 Hz), o si grave de um baixo de cinco
cordas (31 Hz) e um de quatro cordas afinado em lá. Antes, ajuste Settings › `Tuner` › `Six-string view` para `Off`
(ou, no waveod Studio, Global › Tuner › Six-string view): as seis colunas são feitas para as cordas soltas da guitarra,
e os harmônicos de uma corda do baixo podem fazê-las aparecer de vez em quando. As notas abaixo de 52 Hz demoram um pouco mais para aparecer,
cerca de 75 a 90 ms em vez de 50, porque uma nota tão grave precisa de mais tempo para ser medida.

### Como abrir o afinador

- Pise em **A** e **B** juntos (como vem de fábrica: uma ação de todos os presets, em todos os modos; veja
  [Pares e a tecla do preset](07-controls.md#pares-e-a-tecla-do-preset) para mudar isso).
- Na tela do menu, toque em `Tuner` ([A tela do menu](01-getting-around.md#a-tela-do-menu)).
- Nos ajustes, selecione o grupo `Tuner` (a linha dele diz `1 of 2 · MENU: more · hold or tap: open`) e toque nele
  de novo, ou segure o **knob MENU**.
- Um footswitch, um footswitch externo ou uma mensagem MIDI configurados para `Tuner` (veja
  [Funções](07-controls.md#funções)), ou o control change MIDI 58
  ([Mensagens MIDI fixas](07-controls.md#mensagens-midi-fixas)).

### Como afinar uma corda

1. Abra o afinador.
2. Toque uma corda solta e deixe soar.
3. Gire a tarraxa até a agulha ficar sobre a linha central alta e a nota ficar verde (no strobe: até as listras
   pararem).
4. Afine as outras cordas, depois aperte **EXIT** ou pise em qualquer um dos footswitches **A** a **D**.

Para conferir as seis de uma vez, toque todas as cordas soltas juntas e afine cada coluna âmbar até ela ficar verde.

### Frequência de referência e mudo

Eles ficam em Settings › `Tuner` ([`Tuner`](12-global.md#tuner)):

- `A4 reference`: a frequência do A4, de 430 a 450 Hz (440 Hz como vem de fábrica). A linha de baixo do afinador e o
  cartão `Tuner` da tela do menu mostram essa frequência.
- `Sound while tuning`: `Muted` (como vem de fábrica) silencia as saídas enquanto o afinador está aberto, inclusive a
  bateria e um loop que esteja tocando; `On` deixa você se ouvir enquanto afina.
- `Tuner view`: `Needle` ou `Strobe` (veja [O strobe](#o-strobe)).
- `Six-string view`, depois de apertar o **knob MENU**: `On` (como vem de fábrica) ou `Off` (veja
  [As seis cordas de uma vez](#as-seis-cordas-de-uma-vez)).
