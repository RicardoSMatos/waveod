# 6. Cenas

Uma cena é uma versão do mesmo preset: os mesmos efeitos na mesma cadeia, com outros blocos ligados e alguns knobs
em outros valores. Cada preset tem quatro cenas. Chamar uma cena muda o som na hora, sem nenhum corte, então você
pode passar de um som limpo de base para um solo com delay no meio de uma música.

## O que uma cena guarda

- **Quais blocos estão ligados.** Cada cena tem o seu próprio liga e desliga para cada bloco.
- **Os valores dos knobs de cena.** Um **knob de cena** é um knob de um bloco que tem um valor próprio em cada cena.
  Um preset pode ter até 32 deles.

Todo o resto é compartilhado pelas quatro cenas: quais efeitos estão na cadeia e onde, todos os outros knobs, o
andamento e o volume do preset, e o que os footswitches, os pedais e os moduladores fazem. Um bloco que você adiciona
à cadeia começa ligado em todas as cenas. Um bloco que você troca por outro efeito (`Replace the effect`) mantém o
seu liga e desliga em cada cena, mas os knobs dele deixam de ser knobs de cena.

Até você mudá-las, as quatro cenas são iguais. Chamar uma cena não é uma alteração: o preset não precisa ser salvo
por causa disso. Quando você salva, a pedaleira também guarda qual cena estava tocando, e o preset começa nessa cena
da próxima vez que você o carregar.

## Tocando com cenas

O jeito mais fácil é o modo Cenas: **A** a **D** chamam as cenas 1 a 4 (como vem de fábrica), e a tela inicial do
modo Cenas mostra as cenas; nessa tela você também pode tocar em uma cena.
[A tela inicial do modo Cenas](02-playing-live.md#a-tela-inicial-do-modo-cenas) descreve essa tela.

Em qualquer modo você também pode chamar uma cena:

- com um footswitch que tenha uma ação para chamar uma cena, a próxima cena ou a anterior
  ([Cenas](07-controls.md#cenas));
- deslizando o botão da cena na barra superior: para a esquerda para a próxima cena, para a direita para a anterior;
- pelo menu de cenas ([abaixo](#o-menu-de-cenas));
- com uma mensagem MIDI: control change 30, valores 0 a 3 ([Mensagens MIDI fixas](07-controls.md#mensagens-midi-fixas)).

Quando você chama uma cena a partir de qualquer tela que não seja a tela inicial do modo Cenas, uma mensagem mostra o
nome dela por um momento (`Scene 2` enquanto ela não tem nome próprio).

Os knobs da nova cena chegam aos novos valores aos poucos, em cerca de 30 milissegundos, para que um salto de nível
ou de timbre não dê estalo. Chaves, escolhas de uma lista e knobs com poucos passos mudam na hora, e o mesmo vale
para os knobs de um bloco que a nova cena liga e para os knobs que um modulador está movendo.

## Onde as cenas são editadas

Você monta as cenas onde as ouve: na cadeia e na tela de um bloco. O que você muda ali vai para as quatro cenas ou só
para a cena que está tocando, e o botão da cena diz qual das duas coisas acontece.

### O botão da cena

O **botão da cena** na barra superior mostra a cena que está tocando, de `C1` a `C4`. Toque nele para abrir o menu de
cenas; deslize-o para o lado para ir à próxima cena ou à anterior
([Primeiros passos](01-getting-around.md#a-barra-superior)). Ele está sempre na cadeia; fica na ponta direita da barra na
tela de um bloco e na tela do microfone; e aparece nas telas iniciais dos modos Presets e Stomp e no afinador
enquanto as cenas estão em uso. A tela inicial do modo Cenas não tem esse botão: ela mesma mostra as cenas.

- **Cinza:** as cenas não estão em uso. Ligar ou desligar um bloco muda o bloco nas quatro cenas, e os knobs são só
  knobs.
- **Âmbar:** as cenas estão em uso. Ligar ou desligar um bloco muda o bloco só na cena que está tocando, e (como vem
  de fábrica) um knob que você gira vira um knob de cena ([Knobs nas cenas](#knobs-nas-cenas)). O botão `On` / `Off`
  do bloco, na cadeia e na tela dele, também mostra o nome da cena (`C2`).

As cenas estão em uso:

- no modo Cenas;
- depois que você escolhe uma cena para editar: no menu de cenas, deslizando o botão da cena ou segurando uma cena na
  tela inicial do modo Cenas. Isso dura até você carregar outro preset;
- enquanto as cenas do preset já são diferentes: uma cena tem nome, o preset tem knobs de cena, um bloco está ligado
  numa cena e desligado em outra, ou está tocando uma cena que não é a cena 1.

![A cena 2 na cadeia: o delay ligado nesta cena, o Mix dele um knob de cena](../images/06_chain.png)

Na cadeia e na tela de um bloco, um knob de cena mostra `Scene` em âmbar no cartão dele. Na tela de um bloco, um knob
de cena que um pedal ou um footswitch também move mostra, no lugar disso, o nome desse pedal ou footswitch e um sinal
de mais (`EXP 1A +`, por exemplo).

![A tela de um bloco na cena 2: o botão da cena à direita da barra, o Mix um knob de cena](../images/06_edit.png)

### O que mais muda uma cena

Enquanto as cenas estão em uso, um bloco ligado ou desligado por um footswitch (no modo Stomp, por exemplo) ou pela
chave da ponta muda na cena que está tocando, como se você o tivesse ligado ou desligado na tela. O mesmo vale para as
mensagens MIDI que ligam e desligam um bloco ou giram um knob da tela inicial sem estar configuradas como ação
(control changes 43 a 54 e 16 a 21, [Mensagens MIDI fixas](07-controls.md#mensagens-midi-fixas)).

Alguns movimentos só mudam o som do momento: um pedal de expressão e um CC MIDI configurado como ação
([O que um CC faz com as ações dele](07-controls.md#o-que-um-cc-faz-com-as-ações-dele)) ligam e desligam blocos e giram
knobs, e os moduladores giram knobs, sem mudar a cena. A próxima cena que você chamar põe de volta o que está guardado
nela.

## O menu de cenas

![O menu de cenas, antes de escolher uma cena](../images/06_scene_menu.png)

Toque no botão da cena para abrir o menu de cenas, um painel ([Primeiros passos](01-getting-around.md#painéis)) com o
título `Scenes`. Ele mostra as quatro cenas, cada uma com o número, o nome e uma marca para cada bloco da cadeia (na
cor do bloco quando ele está ligado naquela cena). Abaixo delas há três botões e, embaixo de tudo, uma linha que diz o
que vai acontecer com as suas alterações.

Enquanto as cenas não estão em uso, a linha diz `Choose a scene to edit: the blocks and knobs you change stay in it.`

![O menu de cenas enquanto a cena 2 é editada](../images/06_scene_menu_editing.png)

Enquanto elas estão em uso, a cena que está tocando fica âmbar e a linha diz para onde vão as suas alterações:
`What you switch and turn from now on stays in Scene 2.` (com `Manual` escolhido, a linha de
[Knobs nas cenas](#knobs-nas-cenas)).

| Controle | O que faz |
|---|---|
| Tocar em uma cena | Chamar a cena e fechar o menu. A partir daí, as suas alterações vão para ela. |
| Tocar em `Copy to...` | Copiar a cena que está tocando para outra ([abaixo](#como-copiar-uma-cena)). |
| Tocar em `Rename` | Dar nome à cena que está tocando ([abaixo](#como-dar-nome-a-uma-cena)). |
| Tocar em `Back to saved` | Pôr a cena que está tocando de volta como está no preset salvo ([abaixo](#como-desfazer-as-suas-alterações-em-uma-cena)). |
| **knob MENU**: girar | Mover o anel branco pelas cenas e pelos três botões. |
| **knob MENU**: apertar | Escolher o que está no anel. |
| **EXIT**, `Close` ou tocar acima do painel | Fechar o menu. |
| Footswitches | Como sempre. Quando um deles chama uma cena (no modo Cenas, por exemplo), o menu mostra a nova cena. |
| **EFX** | Nada. |
| Outros botões, **knobs 1, 2, 3** | Como na tela por baixo do menu. |

`Copy to...`, `Rename` e `Back to saved` sempre agem sobre a cena que está tocando, não sobre a que está no anel
branco.

### Como copiar uma cena

![Escolhendo para onde copiar a cena 2](../images/06_copy.png)

Copiar é um jeito rápido de começar uma cena que é quase igual a outra.

1. Chame a cena que você quer copiar (toque nela no menu de cenas).
2. Toque no botão da cena e depois em `Copy to...`. O título passa a ser `Copy Scene 2 to...`, os botões somem e a
   cena que está sendo copiada fica esmaecida.
3. Toque na cena para a qual você quer copiar. Os blocos e os knobs de cena dela ficam iguais aos da cena que você
   copiou, o menu fecha e uma mensagem diz `Scene 2 copied to Scene 3`. O nome dela continua o mesmo.

| Controle | O que faz |
|---|---|
| Tocar em uma cena | Copiar para essa cena e fechar o menu. |
| **knob MENU**: girar | Mover o anel branco pelas outras cenas e por `Cancel`. |
| **knob MENU**: apertar | Escolher o que está no anel. |
| **EXIT**, `Cancel`, tocar na cena esmaecida ou tocar acima do painel | Voltar ao menu de cenas sem copiar. |
| **EFX** | Nada. |
| Outros botões, footswitches | Como na tela por baixo do menu. |

### Como dar nome a uma cena

1. Chame a cena.
2. Toque no botão da cena e depois em `Rename`. O teclado de nomes abre, com o título `Scene 2 name` e o nome da cena
   já escrito (`Scene 2` enquanto ela não tem nome próprio).
3. Digite o nome, com até 10 caracteres, e toque em `Done` (ou aperte **SAVE**). **EXIT** volta sem mudar o nome.

[O teclado de nomes](03-saving.md#o-teclado-de-nomes) explica o teclado. O nome aparece no menu de cenas, na tela
inicial do modo Cenas, nos footswitches que chamam a cena e na mensagem quando você a chama. Um nome vazio devolve à
cena o número dela.

### Como desfazer as suas alterações em uma cena

1. Chame a cena.
2. Toque no botão da cena e depois em `Back to saved`. A cena volta a ser como está no preset salvo: os blocos
   ligados e desligados, os valores dos knobs de cena e o nome. Uma mensagem diz `Scene 2 as saved`. As outras cenas
   mantêm as suas alterações.

Os blocos que você adicionou, ou trocou por outro efeito, desde a última vez que salvou ficam como estão. Quando não
há nada salvo na posição do preset, a mensagem é `Preset not saved` e nada muda.

## Como montar as cenas de um preset

1. No modo Presets, carregue o preset e abra a cadeia (aperte o **knob MENU** ou **EFX**). Se o botão da cena
   estiver cinza, monte primeiro o som que as cenas compartilham: o que você muda agora vai para as quatro cenas.
2. Toque no botão da cena e depois na cena 2. Mude só o que é diferente nesta cena: por exemplo, selecione o delay,
   aperte **EFX** para ligá-lo e aumente o mix dele.
3. Faça o mesmo nas outras cenas de que você precisar. A cena 1 fica com o som compartilhado, a não ser que você a
   mude também.
4. Para dar nome a uma cena, chame a cena, toque no botão da cena, toque em `Rename`, digite o nome e toque em `Done`.
5. Chame a cena em que o preset deve começar e aperte **SAVE** duas vezes para salvar o preset com as cenas dele
   ([A tela de salvar](03-saving.md#a-tela-de-salvar)).

No modo Cenas você também pode segurar uma cena na tela inicial do modo Cenas: essa cena passa a tocar e a cadeia
abre nela.

Quando o preset tem cenas próprias, o botão da cena fica âmbar: um knob que você gira então vira um knob de cena (com
`Auto`). Para mudar um knob compartilhado nas quatro cenas, ponha `Knobs in scenes` em `Manual` por um momento, ou
gire o knob e depois faça dele um knob normal de novo: ele fica com o novo valor em todas as cenas
([abaixo](#como-fazer-de-um-knob-um-knob-de-cena-ou-um-knob-normal-de-novo)).

## Knobs nas cenas

Como os knobs viram knobs de cena depende de Settings › `Presets` › `Knobs in scenes`, na segunda página dos ajustes
([`Presets`](12-global.md#presets)):

- `Auto` (como vem de fábrica): enquanto o botão da cena está âmbar, qualquer knob que você gira vira um knob de
  cena: na cadeia, na tela de um bloco, com os knobs da tela inicial (também na tela inicial do modo Cenas) ou com as
  mensagens MIDI que giram esses knobs. A cena que está tocando recebe o novo valor, e as outras cenas ficam com o
  valor que o knob tinha antes. A linha no menu de cenas diz `What you switch and turn from now on stays in Scene 2.`
- `Manual`: só os blocos seguem as cenas sozinhos. Um knob só é um knob de cena quando você faz dele um knob de cena
  ([abaixo](#como-fazer-de-um-knob-um-knob-de-cena-ou-um-knob-normal-de-novo)). A linha no menu de cenas diz
  `Blocks you switch stay in Scene 2; knobs only when set to a value per scene.`

![O menu de cenas com Knobs in scenes em Manual](../images/06_scene_menu_manual.png)

Nos dois casos, girar um knob que já é um knob de cena muda o valor dele só na cena que está tocando.

Um knob movido por um pedal de expressão, um footswitch, um modulador ou um CC MIDI configurado como ação nunca vira
um knob de cena, e o mesmo vale para os knobs ajustados ao escolher um favorito. Cabem 32 knobs
de cena num preset. Quando todos os lugares estão ocupados (em `Auto`), um novo toma o lugar de um knob de cena que
tem o mesmo valor nas quatro cenas; esse volta a ser um knob normal, e o som não muda. Se não houver nenhum assim,
aparece a mensagem `Limit of 32 scene parameters` e o knob que você girou continua sendo um knob normal: ele muda em
todas as cenas.

### Como fazer de um knob um knob de cena, ou um knob normal de novo

![A tela que o cartão de um knob abre: Different in each scene](../images/06_per_scene.png)

1. Na tela do bloco, segure o cartão do knob (ou gire o knob e depois aperte **EXP**). Abre a tela que define o que
   move o knob, `Move a pedal or step on a switch`
   ([Atribuindo um footswitch a um knob](07-controls.md#atribuindo-um-footswitch-a-um-knob)).
2. Toque em `Different in each scene` ou aperte **EFX**. `Yes` faz do knob um knob de cena, com todas as cenas
   começando no valor que ele tem agora. `No` faz dele um knob normal de novo: ele fica com o valor que tem agora, em
   todas as cenas.
3. Aperte **EXIT** (ou **EXP**).

Cuidado: enquanto essa tela está aberta, o próximo pedal que você mexer ou o próximo CC MIDI que a pedaleira receber
passa a mover esse knob, e o mesmo vale para o próximo footswitch em que você pisar (um que já faz alguma coisa em
todos os presets pergunta antes).
