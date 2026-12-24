# 13. Captura

A pedaleira consegue copiar o som de um amplificador, um pré-amplificador ou um pedal de drive seu. Você liga o
aparelho nos jacks do FX loop, a pedaleira toca um sinal de teste através dele por cerca de um minuto, descobre como
o aparelho responde e guarda o resultado num slot `Clone`. Depois disso, um bloco `Clone` toca essa captura em
qualquer preset, sem o aparelho.

Uma captura é o aparelho como ele está ajustado naquele momento: os knobs, o canal, o volume. Para ter duas
regulagens, faça duas capturas. Ela copia timbre e distorção; efeitos do aparelho que se movem ou continuam soando
(tremolo, delay, reverb) não fazem parte dela, então desligue-os antes.

## A tela de captura

![A tela de captura, num slot vazio](../images/13_capture.png)

Abra-a a partir da [tela do menu](01-getting-around.md#a-tela-do-menu): `Utilities`, depois `Capture`. Enquanto ela
está aberta o preset não toca: você ouve o que `Listen to` diz. O preset volta como estava quando você sai.

De cima para baixo:

- **O slot**: o número (`Clone 33`), o nome ou `Empty`, e o que ele guarda (`Capture` ou `NAM`). São 33 slots,
  divididos com as capturas NAM que o waveod Studio grava. À direita, a lista de slots, **‹** e **›**.
- `Listen to`: `Device` toca a sua guitarra através do aparelho, como um loop de efeitos; `Clone` a toca através da
  captura do slot. Passar de um para o outro é como você compara os dois. `Clone` fica apagado quando o slot está
  vazio ou guarda uma captura NAM, que só toca num preset.
- `Device type`: `Amp` para tudo o que não tem alto-falante no som (a saída de linha de um amplificador ou pré, um
  pedal de drive); `Amp + cab` quando o que volta tem um alto-falante ou uma simulação de gabinete. Com `Amp`, ponha
  um bloco `Cabinet` depois do bloco `Clone`, como depois de qualquer amplificador.
- O que ligar, ou como foi a última captura, e o botão `Capture`.

| Controle | O que faz |
|---|---|
| **knob MENU**: girar, ou **knob 1** | O slot anterior ou o próximo. |
| **knob 2** | `Listen to`. |
| **knob 3** | `Device type`. |
| **knob MENU**: apertar, ou tocar em `Capture` | Começar a captura. Num slot em uso, o botão antes pergunta `Replace?`: faça de novo para substituir o que está lá. |
| Tocar em **‹** ou **›** | O slot anterior ou o próximo. |
| Tocar no botão da lista | Todos os slots numa lista ([abaixo](#a-lista-de-slots)). |
| Tocar no nome do slot | Mudar o nome, no teclado de nomes. |
| Tocar num lado de `Listen to` ou `Device type` | Escolher esse lado. |
| **EXIT** ou **‹** na barra superior | Voltar. |
| **EFX**, **CTRL** | Nada. |
| Outros botões, footswitches | Como em todas as telas ([O que os botões fazem em cada tela](01-getting-around.md#o-que-os-botões-fazem-em-cada-tela)). |

### A lista de slots

![A lista de slots, com uma captura no primeiro](../images/13_capture_slots.png)

`Choose a slot` mostra todos os slots, com o número, o nome e o que cada um guarda; o slot escolhido fica âmbar.

| Controle | O que faz |
|---|---|
| **knob MENU**: girar, ou **knob 1** | Mover o anel branco. |
| **knob MENU**: apertar | Escolher o slot que está no anel. |
| Tocar num slot | Escolher esse slot. |
| Arrastar | Rolar a lista. |
| **EXIT**, `Close`, ou tocar acima da lista | Fechar sem mudar. |

## Como capturar um aparelho

**Nunca ligue a saída de alto-falante de um amplificador na pedaleira**: isso pode danificar os dois. Use o send de
efeitos, a saída de linha ou a saída de fones do amplificador, ou uma load box com saída de linha, e mantenha o
alto-falante ou a carga do amplificador ligados como o manual dele diz.

1. Ligue o **FX SEND** na entrada do aparelho, e a saída do aparelho no **FX RETURN**.
2. Abra a tela de captura e escolha um slot. Um slot vazio evita uma pergunta.
3. Deixe `Listen to` em `Device` e toque: você deve ouvir o aparelho. Ajuste-o como quer capturá-lo.
4. Escolha o `Device type`.
5. Aperte o **knob MENU**, ou toque em `Capture`. Nada do que você toca é gravado: a pedaleira usa o sinal dela.

A pedaleira fica muda e ocupada por cerca de 5 minutos. A tela mostra a etapa em que está (`Recording the device`,
`Analysing`, `Fine-tuning`, `Saving`), uma barra e o tempo que falta (`about 3 min left`). Você pode desligar o
aparelho depois de `Recording the device`. Só **EXIT** funciona enquanto isso: ele cancela, e o slot fica como
estava. Um loop gravado no looper se perde.

![Uma captura recém-feita](../images/13_capture_done.png)

Quando termina, a tela diz `Saved`, com o slot e o nome que a captura ganhou (`CAPTURE 01`, o próximo número livre), e
`Listen to` passa para `Clone`. Alterne entre `Device` e `Clone` para comparar os dois, e toque no nome para dar um
nome melhor à captura.

### Quando não funciona

| A tela diz | O que fazer |
|---|---|
| `The FX RETURN clipped: turn the device's output down and capture again.` | O aparelho está alto demais para a pedaleira: abaixe o volume de saída dele (não o ganho, que faz parte do som). |
| `Nothing came back: check the cables and that the device is on and not muted.` | Confira se você ouve o aparelho com `Listen to` em `Device`. |
| `The analysis did not work out`, e um número | O que voltou estava baixo demais ou diferente demais da resposta de um amplificador: aumente um pouco o volume do aparelho e desligue os efeitos dele. |
| `The capture could not be saved in the slot.` | Tente outro slot. |

Em todos esses casos o slot fica como estava.

## Como usar uma captura num preset

1. Na [cadeia](04-chain.md#a-tela-da-cadeia), toque numa posição vazia, ou troque o amplificador.
2. Escolha a categoria `Clone`, depois `Captures`, depois a sua captura pelo nome.
3. Se você capturou com `Amp`, tenha um bloco `Cabinet` depois dela.

Com `Gain` e `Volume` em 50, a captura toca tão alto quanto o aparelho tocava. Veja
[capturas NAM nos slots Clone](../../nam.md) (em inglês) para os detalhes dos slots.
