# Guia Paralelo: O Editor vs. O Decent Sampler Oficial

Este guia foi pensado para **músicos, produtores musicais e criadores de instrumentos virtuais (sound designers)**. Ele explica, sem jargões de informática ou programação, como o trabalho que você faz dentro deste aplicativo se transforma em uma biblioteca pronta para tocar no plugin **Decent Sampler**.

---

## 1. A Filosofia: Uma "Bancada de Estúdio" para Criar Instrumentos

O **Decent Sampler** original é um reprodutor de instrumentos gratuito, leve e muito popular. Porém, originalmente, ele não possui uma tela de criação completa: para criar um instrumento nele, o músico precisava abrir um bloco de notas e digitar centenas ou milhares de linhas de texto técnico (código) descrevendo onde cada nota começa, qual é o volume em decibéis e qual a posição exata em pixels de cada botão na tela.

O **Decent Sampler Editor** resolve esse problema funcionando como uma **DAW ou bancada visual moderna** (semelhante ao fluxo de ferramentas como Kontakt, Ableton Sampler ou UVI Falcon):
- **Você trabalha de forma visual e musical**: arrasta áudios para um teclado, gira botões, desenha curvas de equalização e monta um painel gráfico com o mouse.
- **O Editor faz a tradução nos bastidores**: quando você clica em exportar, o aplicativo converte todas as suas escolhas visuais e musicais para o formato que o Decent Sampler entende.

Para que a criação seja intuitiva, o nosso aplicativo oferece algumas **ferramentas visuais mais avançadas** do que o formato básico do Decent Sampler. Abaixo, explicamos o que é traduzido diretamente e o que passa por uma "adaptação inteligente" do Editor.

---

## 2. Tradução Direta (O Que Você Vê é Exatamente o Que Você Tem)

Estes recursos funcionam de maneira **1 para 1**. Tudo o que você configurar no Editor será lido pelo Decent Sampler sem nenhuma adaptação intermediária:

| Ferramenta no Editor | Como funciona no Decent Sampler Oficial |
| :--- | :--- |
| **Mapeamento de Teclas e Zonas** | A nota raiz (*Root Note*), a extensão de teclas (*Low/High Note*) e a faixa de força do toque (*Velocity*) são idênticas. |
| **Pontos de Corte e Loop de Áudio** | O início, o fim da amostra, os pontos de repetição contínua (*Loop Start/End*) e a suavização de emenda (*Crossfade*) são lidos exatamente nos mesmos pontos do áudio. |
| **Envelope de Volume (ADSR)** | Os tempos de Ataque (*Attack*), Decaimento (*Decay*), Sustentação (*Sustain*) e Liberação (*Release*) de cada grupo ou amostra individual respondem com o mesmo comportamento dinâmico. |
| **Filtros Clássicos** | Filtros de corte de agudos (*Lowpass*), corte de graves (*Highpass*) e faixa central (*Bandpass*), juntamente com a ressonância, têm equivalência direta. |
| **Afinação e Panorama (Pan)** | Ajustes de afinação grossa (semitons), afinação fina (centésimos) e distribuição esquerda/direita funcionam exatamente da mesma forma. |
| **Pedal de Sustain e Legato** | Configurações de resposta ao pedal de sustentação e sobreposição suave de notas (*Legato/Glide*) são transferidas diretamente. |
| **Grupos que Cortam Outros Grupos** | Ideal para chimbal de bateria (*Hi-Hat* fechado cortando o som do *Hi-Hat* aberto). As etiquetas de silenciamento (*Silencing Tags*) são nativas dos dois lados. |
| **Desenho da Interface (Painel)** | A posição e o tamanho de botões giratórios (*Knobs*), controles deslizantes (*Sliders*), botões liga/desliga, menus de escolha, rótulos de texto e imagem de fundo aparecem no mesmo lugar. |
| **Cores do Teclado Virtual** | As cores que você escolhe para identificar regiões de notas ou teclas de troca de articulação (*Keyswitches*) aparecem iguais no teclado inferior do Decent Sampler. |

---

## 3. Os "Superpoderes" do Editor (Ferramentas Assistidas)

Para facilitar a sua vida durante a criação, o Editor agrupa certas tarefas em painéis modernos que não existem como uma peça única dentro do Decent Sampler. Quando você exporta sua biblioteca, o Editor "desmonta e reorganiza" esses painéis de forma inteligente para que o Decent Sampler consiga tocá-los:

### 3.1. O Módulo de Sintetizador (Synth)
- **Como você usa no Editor:** Você cria um único instrumento Sintetizador e, dentro dele, adiciona vários osciladores (por exemplo: uma onda Dente-de-Serra + uma onda Quadrada + um Ruído), controlando o volume geral, o envelope e os efeitos do sintetizador inteiro em um só lugar.
- **O que o Decent Sampler faz:** O Decent Sampler não tem um "bloco de sintetizador com vários osciladores"; ele trata cada gerador de onda como uma camada separada.
- **Como o Editor sincroniza:** Na hora de exportar, o Editor cria automaticamente uma camada independente para cada oscilador do seu sintetizador e copia para todas elas as configurações principais (volume combinado, afinação, envelope, pedal e modulações). Assim, quando o músico tocar uma nota no Decent Sampler, todos os osciladores disparam juntos como um sintetizador completo.

### 3.2. Canais de Submixagem (Buses do Mixer)
- **Como você usa no Editor:** No painel de Mixer, você pode enviar vários grupos sonoros (por exemplo: microfone de perto, microfone de sala e camada de ambiência) para um canal intermediário chamado **Bus**, aplicando um volume geral ou efeitos a esse conjunto.
- **Como o Editor sincroniza:**
  - *Comportamento atual:* O Editor calcula a soma matemática dos volumes entre o grupo e o Bus, e replica a fila de efeitos do Bus para cada grupo que passa por ele, garantindo compatibilidade até com versões mais antigas do Decent Sampler.
  - *Evolução planejada:* Versões recentes do Decent Sampler passaram a aceitar canais de Bus nativos (até 16 canais). O Editor está sendo atualizado para enviar esses canais diretamente, preservando 100% da ambiência compartilhada.

### 3.3. Equalizador Gráfico de Múltiplas Bandas
- **Como você usa no Editor:** Você adiciona um único módulo de Equalizador e cria várias bandas visuais (grave, médio, agudo) na mesma janela para esculpir o timbre.
- **O que o Decent Sampler faz:** Ele não possui um efeito único de equalizador multibanda; ele possui apenas filtros isolados de uma banda por vez.
- **Como o Editor sincroniza:** O Editor divide o seu equalizador visual em vários filtros unitários conectados em fila (em série), um para cada banda ativa que você criou, mantendo o mesmo resultado sonoro.

### 3.4. Reverberação Unificada (Algorítmica vs. Convolução)
- **Como você usa no Editor:** Existe apenas um módulo chamado **Reverb**. Nele, você pode usar os controles tradicionais (tamanho da sala, amortecimento) ou carregar um arquivo de áudio de resposta ao impulso (*Impulse Response / IR*) para simular o espaço real de uma igreja ou estúdio.
- **Como o Editor sincroniza:** O Editor detecta automaticamente se você carregou um arquivo de espaço real (IR). Se carregou, ele ativa o motor de **Convolução** do Decent Sampler; se não carregou, ele ativa o motor de **Reverb Algorítmico** padrão.

### 3.5. Botões de Macro (Um Controle, Vários Destinos)
- **Como você usa no Editor:** Você cria uma Macro para que um único botão na tela do instrumento altere várias coisas ao mesmo tempo (por exemplo: girar o botão "Brilho" abre o filtro, aumenta o volume da camada aguda e adiciona um pouco de reverb).
- **Como o Editor sincroniza:** O Decent Sampler não tem um "sistema de macros" separado, mas permite que um botão tenha várias conexões diretas. O Editor traduz a sua Macro anexando todas as conexões diretamente naquele botão do painel final.

### 3.6. Alternância de Amostras Repetidas (Round-Robin)
- **Como você usa no Editor:** Para evitar o "efeito metralhadora" ao repetir a mesma nota várias vezes, você pode empilhar variações da mesma nota ou escolher modos de alternância sequencial ou aleatória.
- **Como o Editor sincroniza:** Mesmo que você apenas empilhe amostras em posições diferentes (1, 2, 3...) e esqueça de ativar o modo de rotação, o Editor ativa o modo **Round-Robin** automaticamente na exportação para que as variações funcionem no Decent Sampler.

---

## 4. O Que Não Vai para o Decent Sampler (Ou Funciona Só no Editor)

É fundamental saber quais ferramentas do Editor existem apenas para ajudar no seu processo de criação ou pertencem a outros formatos:

1. **Plugins VST3 Externos:**
   - O Editor permite carregar plugins VST3 instalados no seu computador para você testar como o instrumento soa em um contexto de mixagem.
   - **Importante:** O Decent Sampler oficial **não carrega plugins VST3 de terceiros** dentro de uma biblioteca. Para que os efeitos façam parte do instrumento exportado, utilize sempre os **efeitos nativos** do painel do Editor (Reverb, Delay, Chorus, Phaser, Filtro, Equalizador, Saturador/Wave Shaper, Bitcrusher, etc.).
2. **Pré-escuta de Wavetables (Tabelas de Onda no Sintetizador):**
   - Quando você carrega um arquivo de *Wavetable* em um oscilador, o arquivo original é guardado e exportado perfeitamente para o Decent Sampler (que possui leitor nativo de wavetables).
   - Porém, durante a **pré-escuta dentro do Editor**, o sintetizador interno reproduz uma onda Dente-de-Serra (*Saw*) simplificada como referência de afinação e envelope. Ao abrir o instrumento exportado no Decent Sampler oficial, você ouvirá o timbre real da Wavetable.
3. **Exportação para Formato SFZ:**
   - Se você optar por exportar seu projeto para o formato aberto `.sfz` (em vez de Decent Sampler), lembre-se de que o formato SFZ exporta apenas as amostras de áudio mapeadas, envelopes e filtros básicos. O painel visual customizado (botões e imagens) e os osciladores do módulo de sintetizador são exclusivos da exportação para Decent Sampler.

---

## 5. Como a Exportação Protege e Compacta Seus Arquivos

Quando você finaliza seu instrumento e exporta como pacote do Decent Sampler (`.dsbundle` / `.dslibrary`), o Editor realiza três tarefas automáticas para evitar dores de cabeça:

1. **Compactação de Áudio sem Perda de Qualidade (FLAC):**
   - Arquivos WAV comuns (de 8, 16 ou 24 bits) são automaticamente convertidos para o formato **FLAC** dentro do pacote. Isso reduz o tamanho da sua biblioteca pela metade (ou mais) sem perder absolutamente nada da qualidade sonora original.
   - Arquivos em formatos especiais (como WAV de 32 bits ou arquivos de Wavetable) são mantidos intactos em seu formato original por segurança, evitando qualquer erro de leitura no plugin.
2. **Geração Automática da Arte de Fundo:**
   - As caixas decorativas, divisórias e o fundo que você montou no Editor de Interface são fotografados internamente e salvos como uma imagem `background.png` limpa e pronta para o Decent Sampler.
3. **Ajuste Automático da Escala de Volume (Decibéis):**
   - No Decent Sampler, um número sem identificação de unidade pode deixar o instrumento mudo por engano. O Editor formata automaticamente todos os volumes na escala musical correta de decibéis (`dB`), garantindo que o volume que você ouviu no Editor seja o mesmo ao abrir no plugin.

---

## Resumo Rápido para o Seu Fluxo de Trabalho

1. **Crie e Mapeie** suas amostras ou osciladores de sintetizador usando as ferramentas visuais do Editor.
2. **Use Efeitos Internos** (e não VST3 externos) para qualquer efeito que deva fazer parte permanente do instrumento.
3. **Desenhe o Painel Visual** e conecte os botões usando conexões diretas ou Macros.
4. **Exporte e Teste no Plugin Oficial:** Sempre faça uma audição final do pacote exportado dentro do plugin Decent Sampler na sua DAW favorita, especialmente se o seu instrumento utilizar Wavetables ou efeitos compartilhados em Buses.

*Last verified: 2026-11-21*
