# Arquitetura de Transpilação, Workarounds e Matriz de Parâmetros (Decent Sampler vs. Editor)

Este documento define a arquitetura conceitual ("mockup descritivo") de como o modelo interno do **Decent Sampler Editor** se relaciona, sincroniza e transpila para o formato nativo do **Decent Sampler** (`.dspreset` / `.dsbundle`).

Seu objetivo é servir como **fonte única da verdade** para desenvolvedores ao implementar novos recursos ou corrigir comportamentos existentes: nenhuma mudança no modelo de dados, no motor de pré-escuta (*audition engine*) ou no exportador deve ser feita sem consultar esta matriz de equivalência.

---

## 1. Visão Geral: Por Que Existem Diferenças Arquiteturais?

O formato `.dspreset` do Decent Sampler foi projetado como uma **descrição declarativa plana de reprodução** (XML), otimizada para que o plugin oficial carregue rápido e consuma pouca memória. Ele não foi pensado para guardar a intenção de edição de um usuário em uma estação de trabalho visual.

Por outro lado, o **Decent Sampler Editor** precisa oferecer uma experiência de autoria estruturada (semelhante a uma DAW modular), onde o criador raciocina em termos de:
- **Sintetizadores multi-oscilador** como uma unidade coesa;
- **Canais de submixagem (Buses)** em um mixer visual;
- **Equalizadores paramétricos multibanda** em um único gráfico;
- **Controles de Macro** nomeados que modulam múltiplos alvos;
- **Pré-escuta em tempo real** livre de bloqueios (*real-time safe*).

Para conciliar esses dois mundos, a aplicação opera com **dois caminhos paralelos que leem o mesmo modelo central**, mas convertem os conceitos de alto nível de formas distintas:
1. **Caminho de Pré-escuta (Audition Path):** Converte o modelo em estruturas de memória pré-alocadas (`RenderZone` e `MixGraph`) consumidas em tempo real por `AudioEngine`.
2. **Caminho de Transpilação (Export Path):** Converte o mesmo modelo em uma árvore DOM intermediária (`DsDocument` / `DsNode`) que achata, decompõe ou adapta as abstrações do editor em tags XML que o Decent Sampler oficial compreende.

> **Regra Invariante:** Se um recurso ou *workaround* existe no Editor, o **Caminho de Pré-escuta** e o **Caminho de Transpilação** precisam produzir **resultados acusticamente equivalentes**. Sempre que o Editor simular algo de forma diferente do que o XML exportado produzirá, essa divergência deve estar documentada explicitamente aqui.

---

## 2. Mockup Descritivo da Arquitetura de Camadas e Sincronização

O diagrama abaixo descreve o fluxo conceitual dos dados desde a interação visual do usuário até o arquivo `.dsbundle` final, sem depender de detalhes de sintaxe C++:

```text
┌───────────────────────────────────────────────────────────────────────────────────┐
│ 1. CAMADA DE MODELO DE AUTORIA (Memória / GUI Thread - CoreLib)                   │
│    Representa a intenção criativa do usuário com suporte total a Undo/Redo.       │
│                                                                                   │
│    [ProjectManager]                                                               │
│     ├── Grafo de Áudio e Grupos (SampleGroup / BusNode / AudioNodeBase)           │
│     │    ├── Containers de Synth (isSynthContainer = true)                        │
│     │    │    └── Osciladores Filhos (isOscillator = true, synthParentId)         │
│     │    ├── Grupos de Amostras (SampleGroup + lista de Zones / micLayers)        │
│     │    ├── Submixes (BusNode com fader de ganho e lista insertEffects)          │
│     │    └── Efeitos de Inserção (Reverb, EQ Multibanda, Delay, Filtro, etc.)     │
│     ├── Estado Global (AudioStateModel: Volume Master, LFOs, Envelopes, Macros)   │
│     └── Estado de Interface (UiStateModel: Abas, Knobs, Sliders, Botões, Imagens) │
└───────────────────┬───────────────────────────────────────────┬───────────────────┘
                    │                                           │
   (A) Sincronização em Tempo Real             (B) Sincronização de Exportação (Imutável)
       (Apenas Leitura / Atômico)                  (TranspilersLib)
                    │                                           │
                    ▼                                           ▼
┌───────────────────────────────────────┐   ┌───────────────────────────────────────┐
│ 2A. CAMADA DE PRÉ-ESCUTA (Audition)   │   │ 2B. CAMADA DE TRANSPILAÇÃO (Builders) │
│     [AudioGraphBuilder]               │   │     [DecentSamplerTranspiler]         │
│                                       │   │                                       │
│ • Achata Containers de Synth em zonas │   │ • [DsGroupBuilder]                    │
│   tocáveis com parâmetros somados.    │   │   - Ignora o container pai do Synth e │
│ • Constrói MixGraph em memória para   │   │     soma ganho/pan/tuning nos filhos. │
│   roteamento de grupos -> buses.      │   │   - Resolve cadeias de Bus (busChain) │
│ • Converte volumes de dB para escala  │   │     e formata volumes com sufixo "dB".│
│   linear (multiplicador float).       │   │   - Promove zonas empilhadas para     │
│ • Envia ponteiros prontos via fila    │   │     seqMode="round_robin".            │
│   lock-free para [AudioEngine].       │   │                                       │
│                                       │   │ • [DsEffectBuilder]                   │
│ • Limitações de Pré-escuta:           │   │   - Decompõe Equalizador de N bandas  │
│   - Osciladores Wavetable tocam como  │   │     em N tags <effect> em série.      │
│     onda Saw (PolyBLEP) no motor C++. │   │   - Alterna Reverb entre "reverb" e   │
│   - Plugins VST3 externos tocam na    │   │     "convolution" conforme irPath.    │
│     pré-escuta, mas não são           │   │   - Calcula o índice posicional real  │
│     exportáveis para o Decent Sampler.│   │     de cada efeito para os bindings.  │
│                                       │   │                                       │
│                                       │   │ • [DsUiBuilder]                       │
│                                       │   │   - Traduz widgets para tags nativas  │
│                                       │   │     ou <control custom_skin_...>.     │
│                                       │   │   - Converte cores #RRGGBB -> AARRGGBB│
│                                       │   │   - Expande Macros em N <binding>     │
│                                       │   │     dentro do próprio controle de UI. │
└───────────────────────────────────────┘   └───────────────────┬───────────────────┘
                                                                │
                                                                ▼
┌───────────────────────────────────────────────────────────────────────────────────┐
│ 3. CAMADA DE REPRESENTAÇÃO INTERMEDIÁRIA E EMPACOTAMENTO (DsDom & BundleExporter) │
│                                                                                   │
│    [DsDocument / DsNode] (Árvore XML em Memória)                                  │
│     └── <DecentSampler minVersion="...">                                          │
│          ├── <ui> ... </ui>                                                       │
│          ├── <groups> ... </groups>                                               │
│          ├── <effects> ... </effects>                                             │
│          ├── <modulators> ... </modulators>                                       │
│          └── <midi> ... </midi>                                                   │
│                                                                                   │
│    [BundleExporter::exportToDecentSampler]                                        │
│     ├── Gera arquivo XML (.dspreset)                                              │
│     ├── Renderiza elementos decorativos da UI em "background.png"                 │
│     ├── Converte amostras WAV (PCM 8/16/24-bit) para FLAC via [FlacEncoder]       │
│     ├── Preserva Wavetables e WAVs 32-bit float sem recodificação                 │
│     └── Compacta tudo no pacote ZIP final (.dsbundle / .dslibrary)                │
└───────────────────────────────────────────────────────────────────────────────────┘
```

---

## 3. Catálogo Detalhado de Workarounds (O Que Fazemos, Por Que e Como Sincroniza)

Abaixo estão documentadas todas as pontes arquiteturais (*workarounds*) que traduzem conceitos exclusivos do Editor para estruturas válidas no Decent Sampler.

### 3.1. Módulo de Sintetizador (`Synth Container`)
- **Conceito no Editor:** Um objeto pai (`SampleGroup` com `isSynthContainer = true`) que agrupa múltiplos osciladores (`SampleGroup` com `isOscillator = true` e `synthParentId` apontando para o pai). O usuário ajusta envelope principal, volume, afinação, filtro e modulações no container pai.
- **Limitação do Decent Sampler:** O formato `.dspreset` não possui hierarquia de subgrupos nem um container `<synth>`. Cada oscilador precisa residir dentro de seu próprio `<group>` de primeiro nível.
- **Mecanismo de Sincronização (`DsGroupBuilder` e `AudioGraphBuilder`):**
  1. O container pai (`isSynthContainer`) é **descartado** na geração de tags `<group>`.
  2. Ao exportar cada oscilador filho, o transpiler localiza o pai via `synthParentId` e realiza a **composição algébrica e lógica**:
     - **Aditivos:** `volume` (em dB), `pan` e `tuning` do pai são **somados** aos valores individuais do oscilador filho.
     - **Herdados do Pai:** `trigger`, `seqMode`, `silencedByTags`, `silencingMode`, `loCC64`, `hiCC64`, `legato` e `glideTime` são copiados diretamente do container pai.
     - **Roteamento de Bus:** Se o filho não tiver um Bus próprio atribuído, ele herda o Bus conectado ao container pai.
     - **Modulação e Efeitos:** Os roteamentos de modulação do pai são anexados aos do filho.
- **Cuidado para Manutenção Futura:** Qualquer novo atributo adicionado à aba de Sintetizador (no container pai) **precisa obrigatoriamente** ser propagado para os filhos tanto em `DsGroupBuilder::visit` quanto em `AudioGraphBuilder::buildRenderGraph`.

### 3.2. Canais de Submixagem (`Buses`) — Estado Atual vs. Evolução Nativa
- **Conceito no Editor:** Grupos podem ser roteados para nós `BusNode` (que podem alimentar outros Buses em cascata), cada qual com seu fader de volume e rack de `insertEffects`.
- **Como Está Implementado Hoje (Workaround de Achatamento em `DsGroupBuilder`):**
  - Quando o exportador foi escrito, o alvo mínimo do XML foi fixado em `minVersion="1.10.0"` (`DecentSamplerTranspiler::generate`). Nessa versão legada, o transpiler assume que buses não existem no formato.
  - A função `busChain` percorre os buses conectados ao grupo (com limite de profundidade para evitar loops infinitos), **soma o ganho em dB** de todos os buses ao volume do grupo e **replica os efeitos de inserção do Bus** para dentro do bloco `<effects>` individual de cada grupo que alimenta aquele Bus.
  - **Desvantagem Acústica Conhecida:** Enquanto na pré-escuta do Editor um Reverb colocado em um Bus processa a soma dos grupos em uma única cauda espacial, no XML exportado pelo workaround ele vira $N$ instâncias independentes de Reverb (uma por grupo), alterando a resposta acústica e aumentando o consumo de CPU no Decent Sampler.
- **Oportunidade de Evolução Arquitetural (Suporte Nativo do Decent Sampler v1.12.0+):**
  - A documentação oficial de referência incluída no repositório (`docs/03-decent-sampler-reference/decentsampler-developers-guide-readthedocs-io-en-stable.md`, Seção 1.9 *"Buses"*) confirma que, **a partir da versão 1.12.0, o Decent Sampler suporta nativamente até 16 buses de áudio** através do bloco `<buses><bus ...><effects>...</effects></bus></buses>`, roteados via `output1Target="BUS_1"` nos grupos.
  - **Diretriz para Atualização:** Ao atualizar o atributo de `DecentSamplerTranspiler` para `minVersion="1.12.0"` (ou `1.20.0`, já exigido por Wavetables), podemos substituir o workaround de replicação de efeitos pela emissão direta da tag `<buses>`, alinhando 100% o comportamento do mixer do Editor com o motor nativo do Decent Sampler.

### 3.3. Equalizador Multibanda (`EqualizerNode`)
- **Conceito no Editor:** Um único nó de efeito contendo uma lista dinâmica de bandas (`EqBand`: `LowPass`, `HighPass`, `BandPass`, `Notch`, `Peak`, `LowShelf`, `HighShelf`), editadas em uma curva de resposta unificada.
- **Limitação do Decent Sampler:** O Decent Sampler possui apenas filtros/equalizadores de banda única (`lowpass`, `hipass`, `bandpass`, `notch`, `peak`, `lowshelf`, `hishelf`).
- **Mecanismo de Sincronização (`DsEffectBuilder`):**
  - O `EqualizerNode` é desmembrado em múltiplos elementos `<effect>` consecutivos, um para cada banda existente.
  - O atributo `gain` só é emitido para os tipos em que o ganho faz sentido (`peak`, `lowshelf`, `hishelf`).
  - **Impacto nos Índices de Binding (`getEffectPosition`):** No Decent Sampler, automações de UI referenciam efeitos pela sua **posição numérica na lista final** (`effect[0]`, `effect[1]`, etc.). Por isso, `DsEffectBuilder::getEffectPosition` soma o número total de bandas de um `EqualizerNode` (e ignora efeitos em *bypass*) para que os knobs vinculados a efeitos subsequentes apontem para o índice correto.

### 3.4. Nó Unificado de Reverberação (`ReverbNode`)
- **Conceito no Editor:** Um único efeito `ReverbNode` na interface que possui parâmetros algorítmicos (`roomSize`, `damping`, `wetLevel`) e também um campo opcional para arquivo de resposta ao impulso (`irPath`).
- **Limitação do Decent Sampler:** O formato separa reverberação sintética (`type="reverb"`) de reverberação por convolução (`type="convolution"`).
- **Mecanismo de Sincronização (`DsEffectBuilder`):**
  - Se `irPath` estiver vazio, emite `<effect type="reverb" roomSize="..." damping="..." wetLevel="..."/>`.
  - Se `irPath` estiver preenchido, emite `<effect type="convolution" irFile="..." mix="..."/>`.

### 3.5. Escala de Volume: Decibéis no Modelo vs. Multiplicador Linear no XML
- **Conceito no Editor:** Todos os volumes de grupos, zonas e buses são armazenados internamente como `double` representando **decibéis** (`0.0` = ganho unitário / volume original; valores negativos atenuam; valores positivos amplificam).
- **Armadilha do Formato Decent Sampler:** Se o XML contiver um número puro sem unidade (ex: `volume="0.0"`), o Decent Sampler interpreta esse número como um **multiplicador linear** (`0.0` = silêncio absoluto!). Ele só interpreta como decibéis se houver o sufixo explícito `"dB"` (ex: `volume="-6.0dB"`).
- **Mecanismo de Sincronização:**
  - **Na Exportação (`setVolumeDb` em `DsGroupBuilder`):** Qualquer valor diferente de zero é formatado com o sufixo `"dB"`. Quando o valor é exatamente `0.0 dB` (dentro de uma margem de `0.0001`), o atributo `volume` é **omitido inteiramente** do XML (pois o padrão do Decent Sampler já é ganho unitário).
  - **Exceção do Efeito de Ganho (`GainNode`):** No efeito `<effect type="gain">`, o Decent Sampler exige um número puro em `level="..."` acompanhado do atributo separado `levelUnit="decibels"`.
  - **Na Pré-escuta (`AudioGraphBuilder`):** Converte todos os valores em dB para multiplicadores lineares ($10^{\text{dB}/20}$) antes de entregá-los à thread de áudio.

### 3.6. Modos de Alternância (`Round-Robin`)
- **Conceito no Editor:** Oferece na interface os modos `normal`, `round_robin`, `random` e `true_random`, além de permitir definir `seqPosition` em cada zona.
- **Mecanismo de Sincronização (`DsGroupBuilder`):**
  - Os modos `random` e `true_random` são normalizados e emitidos como `seqMode="round_robin"` para garantir rotação consistente entre amostras empilhadas.
  - **Promoção Automática:** Se o usuário deixar o grupo em modo `normal`, mas configurar qualquer zona com `seqPosition > 1`, o transpiler promove automaticamente o grupo para `seqMode="round_robin"` (caso contrário, o Decent Sampler ignoraria as posições empilhadas ou tocaria todas simultaneamente).

### 3.7. Sistema de Macros (`MacroControl`)
- **Conceito no Editor:** O usuário define controles de Macro globais no projeto e vincula uma Macro a vários parâmetros de grupos ou efeitos; na interface gráfica, um `UiKnob` ou `UiSlider` é configurado para controlar aquela Macro (`targetParameter = "macro_N"`).
- **Limitação do Decent Sampler:** Não existe uma entidade `<macro>` intermediária no formato `.dspreset`.
- **Mecanismo de Sincronização (`DsUiBuilder`):**
  - Ao exportar um controle visual (`UiKnob` ou `UiSlider`) cujo destino é `"macro_N"`, o `DsUiBuilder` consulta a lista de alvos (`MacroTarget`) daquela Macro e injeta **múltiplos elementos `<binding>` diretamente dentro do controle visual**.

### 3.8. Normalização de Cores e Controles com Textura (*Filmstrips*)
- **Cores (`sanitizeColor` em `DsUiBuilder`):** O Qt trabalha com strings hexadecimais `#RRGGBB` ou `#AARRGGBB`. O Decent Sampler exige 8 caracteres hexadecimais no formato `AARRGGBB` **sem o símbolo `#`**. O transpiler remove o `#` e prefixa `FF` (100% opaco) quando o canal alfa não está presente.
- **Knobs e Sliders com Textura (`filmstripPath`):** No Decent Sampler, um knob padrão sem imagem usa a tag `<labeled-knob>`, e um slider padrão usa `<slider>`. Porém, se o usuário associar uma tira de imagem (*filmstrip*), o Decent Sampler exige que a tag mude para `<control style="custom_skin_vertical_drag" customSkinImage="..." ...>`. O `DsUiBuilder` faz essa troca de tag transparentemente.

### 3.9. Codificação FLAC Própria e Empacotamento de Wavetables
- **Conceito no Editor:** Exportação compactada sem dependências externas pesadas.
- **Mecanismo de Sincronização (`BundleExporter` e `FlacEncoder`):**
  - `BundleExporter::getBundleSampleName` é o **único ponto autorizado** a decidir o nome e a extensão que uma amostra terá dentro do pacote `.dsbundle`. Isso porque o XML `.dspreset` é gerado *antes* da gravação física dos arquivos no ZIP, e ambos precisam concordar exatamente sobre se um arquivo virou `.flac` ou manteve `.wav`.
  - Apenas arquivos WAV PCM inteiros de 8, 16 ou 24 bits são convertidos para `.flac`.
  - **Wavetables nunca são convertidas para FLAC:** Mesmo sendo arquivos `.wav`, as wavetables dos osciladores são coletadas separadamente e mantidas como `.wav` descomprimido dentro da pasta `Samples/`, pois o leitor de wavetables do Decent Sampler requer os frames PCM originais.

---

## 4. Matriz Completa de Ferramentas, Tags e Parâmetros

Esta tabela mapeia cada elemento da especificação oficial do Decent Sampler contra a implementação atual do Editor.

### 4.1. Estrutura Raiz e Grupos de Áudio

| Elemento / Parâmetro Decent Sampler | Onde Vive no Modelo do Editor | Status Atual | Como Está Implementado / Regra de Sincronização |
| :--- | :--- | :--- | :--- |
| `<DecentSampler minVersion="...">` | `DecentSamplerTranspiler::generate` | ⚠️ **Requer Atualização** | Atualmente fixado em `"1.10.0"`. Deve ser atualizado para `"1.20.0"` quando recursos modernos (como Wavetables ou `<buses>`) forem utilizados. |
| `<groups volume="..." globalTuning="...">` | `AudioStateModel::globalVolume` | ✅ **Implementado** | Emite `globalVolume` formatado com sufixo `"dB"` via `setVolumeDb`. |
| `<group name="...">` | `SampleGroup::name` | ✅ **Implementado** | Exportado para grupos de amostras e osciladores; omitido para `isSynthContainer`. |
| `<group volume="..." pan="..." tuning="...">` | `SampleGroup` + `BusNode` + Container Pai | ✅ **Implementado** | Compõe (soma) o volume/pan/tuning do grupo com o container de synth pai e com a cadeia de buses (`busChain`). Volume emitido em `"dB"`. |
| `<group attack="..." decay="..." sustain="..." release="...">` | `SampleGroup::ampEnv` (`ADSR`) | ✅ **Implementado** | Emitido diretamente em segundos (Attack, Decay, Release) e nível normalizado 0.0–1.0 (Sustain). |
| `<group attackCurve="..." decayCurve="..." releaseCurve="...">` | `ADSR::attackCurve`, `decayCurve`, `releaseCurve` | ✅ **Implementado** | Emitido apenas quando diferente de `0.0` (curva linear padrão). |
| `<group trigger="...">` | `SampleGroup::trigger` | ✅ **Implementado** | Suporta `attack`, `release`, `first`, `legato`. Osciladores filhos herdam do container de Synth pai. |
| `<group seqMode="..." seqLength="...">` | `SampleGroup::seqMode` | ✅ **Implementado (com Workaround)** | Mapeia `random` e `true_random` para `round_robin`. Promove `normal` para `round_robin` se alguma zona tiver `seqPosition > 1`. |
| `<group tags="..." silencedByTags="..." silencingMode="...">` | `SampleGroup::tags`, `silencedByTags`, `silencingMode` | ✅ **Implementado** | Permite grupos de corte mútuo (ex: Hi-Hat). Herdados do pai em containers de Synth. |
| `<group loCC64="..." hiCC64="...">` | `SampleGroup::sustainPedalCondition` | ✅ **Implementado** | Filtra disparo de grupos conforme estado do pedal de sustain (`down` $\to$ 64–127; `up` $\to$ 0–63). |
| `<group legato="..." glideTime="..." glideMode="...">` | `SampleGroup::legatoEnabled`, `glideTime`, `glideMode` | ✅ **Implementado** | Emite `legato="true"`, `glideTime` e `glideMode` quando ativado no grupo ou no container de Synth pai. |
| `<group output1Target="..." output1Volume="...">` | Roteamento para `BusNode` | 🔄 **Workaround Legado** | Atualmente resolvido achatando os buses nos grupos. Planejado para migrar para roteamento nativo `<buses>` (v1.12.0+). |

### 4.2. Amostras (`<sample>`) e Camadas de Microfone (`micLayers`)

| Elemento / Parâmetro Decent Sampler | Onde Vive no Modelo do Editor | Status Atual | Como Está Implementado / Regra de Sincronização |
| :--- | :--- | :--- | :--- |
| `<sample path="...">` | `Zone::samplePath` / `MicLayer::samplePath` | ✅ **Implementado** | No exportador `.dsbundle`, o caminho é substituído por `Samples/<nome_seguro>.flac` (ou `.wav`) via `BundleExporter::getBundleSampleName`. |
| `loNote`, `hiNote`, `rootNote` | `Zone::lowKey`, `highKey`, `rootKey` | ✅ **Implementado** | Mapeamento MIDI direto (0–127). |
| `loVel`, `hiVel` | `Zone::lowVelocity`, `highVelocity` | ✅ **Implementado** | Faixa de velocidade MIDI (1–127). |
| `start`, `end` | `Zone::startFrame`, `endFrame` | ✅ **Implementado** | Emitido quando `startFrame > 0` ou `endFrame > 0` para recorte não-destrutivo da amostra. |
| `loopEnabled`, `loopStart`, `loopEnd`, `loopCrossfade` | `Zone::loopMode`, `loopStart`, `loopEnd`, `loopCrossfade` | ✅ **Implementado** | Ativa `loopEnabled="true"` quando `loopMode != NoLoop` e emite os frames de início, fim e tamanho do crossfade. |
| `volume`, `pan`, `tuning` (por amostra) | `Zone::volume`, `pan`, `tuneFine`, `tuneCoarse` | ✅ **Implementado** | `tuning` combina `tuneCoarse + (tuneFine / 100.0)`. Se a zona possuir `micLayers`, cada camada gera um `<sample>` separado com volume/pan compostos. |
| `seqPosition` | `Zone::seqPosition` | ✅ **Implementado** | Emitido quando `seqPosition > 1` ou quando o grupo está em modo round-robin. |
| `attack`, `decay`, `sustain`, `release` (por amostra) | `Zone::useLocalAmpEnv`, `Zone::localAmpEnv` | ✅ **Implementado** | Sobrescreve o ADSR do grupo na amostra específica quando `useLocalAmpEnv = true`. |
| `keySwitch` (Rótulo de Keyswitch) | `Zone::keyswitchNote`, `keyswitchLabel` | ✅ **Implementado** | Emite `keySwitch` na amostra e colore automaticamente a tecla correspondente em `<keyboard>` com destaque vermelho (`FFFF4444`). |

### 4.3. Síntese e Osciladores (`<oscillator>`)

| Elemento / Parâmetro Decent Sampler | Onde Vive no Modelo do Editor | Status Atual | Como Está Implementado / Regra de Sincronização |
| :--- | :--- | :--- | :--- |
| `<oscillator waveform="...">` | `SampleGroup::oscParams` (`OscillatorParams`) | ✅ **Implementado** | `DsGroupBuilder` emite o atributo oficial `waveform="..."` (`sine`, `saw`, `square`, `triangle`, `noise`, `pluck`, `wavetable`, `harmonic`, `fm6op`) em `<oscillator>`, importável via `DsPresetImporter`. |
| Formas de onda (`sine`, `saw`, `square`, `triangle`, `noise`, `pluck`, `wavetable`) | `OscillatorParams::waveform` | ⚠️ **Parcial na Pré-escuta** | Exporta todas as formas para o XML. Na **pré-escuta interna** (`Oscillator`), `sine/saw/square/triangle/noise` usam PolyBLEP, `pluck` usa Karplus-Strong, mas **`wavetable` faz fallback para onda `saw`**. |
| `damping`, `pluckType` | `OscillatorParams::damping`, `pluckType` | ✅ **Implementado** | Emitidos quando a forma de onda é `"pluck"`. |
| `wavetableFile`, `wavetablePosition`, `wavetableFrameInterpolation` | `OscillatorParams::wavetablePath`, `wavetablePosition`, `wavetableInterpolation` | ✅ **Implementado** | Quando `waveform == "wavetable"`, o arquivo `.wav` é copiado sem compressão FLAC para `Samples/` e referenciado em `wavetableFile`. |
| `unisonVoices`, `unisonDetune`, `stereoSpread` | `OscillatorParams::unisonVoices`, `unisonDetune`, `stereoSpread` | ❌ **Apenas Modelo** | Os campos existem na struct `OscillatorParams`, mas não são processados no DSP de pré-escuta nem possuem atributo equivalente emitido no XML. |

### 4.4. Efeitos (`<effects>` e `<filter>`)

| Elemento / Parâmetro Decent Sampler | Onde Vive no Modelo do Editor | Status Atual | Como Está Implementado / Regra de Sincronização |
| :--- | :--- | :--- | :--- |
| `<filter type="..." frequency="..." resonance="...">` (Filtro de Grupo) | `SampleGroup::filterEnabled`, `filterType`, `cutoff`, `resonance` | ✅ **Implementado** | Emite filtro nativo do grupo (`lowpass`, `hipass`, `bandpass`, `notch`, `peak`) e binding opcional de `keytrack`. |
| `<effect type="lowpass\|hipass\|bandpass\|notch\|peak">` (Nó de Filtro) | `FilterNode` (na cadeia Master ou Insert de Grupo/Bus) | ✅ **Implementado** | Suporta tipos de 2 polos e 4 polos (`lowpass_4pl`), `frequency`, `resonance` e `gain` (para `peak`). |
| Equalizador Multibanda (Série de `<effect>`) | `EqualizerNode` (`bands`) | ✅ **Implementado (Workaround)** | Decompõe $N$ bandas em $N$ tags `<effect>` sequenciais. Ajusta cálculo de índice em `getEffectPosition`. |
| `<effect type="reverb">` | `ReverbNode` (sem `irPath`) | ✅ **Implementado** | Emite `roomSize`, `damping` e `wetLevel`. |
| `<effect type="compressor">` | `CompressorNode` (DS 1.43.3+) | ✅ **Implementado** | Emite `threshold`, `ratio`, `attack`, `release`, `inputGain`, `outputGain`, `autoBypass` e eleva automaticamente `minVersion="1.43.3"` via `GraphCompiler`. Faceplate compartilhada com o plugin VST3. |
| `<effect type="convolution">` | `ReverbNode` (com `irPath` preenchido) | ✅ **Implementado** | O XML emite `type="convolution" irFile="..." mix="..."`, e o `BundleExporter` coleta e empacota o arquivo `irPath` dentro do `.dsbundle` / `.dslibrary` com nome seguro. |
| `<effect type="delay">` | `DelayNode` | ✅ **Implementado** | Emite `delayTimeFormat="seconds"`, `delayTime`, `feedback`, `stereoOffset`, `wetLevel`. |
| `<effect type="chorus">` | `ChorusNode` | ✅ **Implementado** | Emite `modDepth`, `modRate`, `mix`. |
| `<effect type="phaser">` | `PhaserNode` | ✅ **Implementado** | Emite `modDepth`, `modRate`, `centerFrequency`, `feedback`, `mix`. |
| `<effect type="gain">` | `GainNode` | ✅ **Implementado** | Emite `level` (número puro) + `levelUnit="decibels"`. |
| `<effect type="wave_folder">` | `WaveFolderNode` | ✅ **Implementado** | Emite `drive` e `threshold`. |
| `<effect type="wave_shaper">` | `WaveShaperNode` | ✅ **Implementado** | Emite `drive`, `boostLevel`, `outputLevel`. |
| `<effect type="bit_crusher">` | `BitcrusherNode` | ✅ **Implementado** | Emite `bitDepth`, `sampleRate`, `mix`. |
| `<effect type="pitch_shift">` | `PitchShifterNode` | ✅ **Implementado** | Emite `semitones` (soma de semitons + cents/100), `grainSize`, `mix`. |
| `<effect type="stereo_simulator">` | `StereoWidthNode` | ✅ **Implementado** | Emite `width` e `delayTime`. |
| Plugins VST3 Externos | `VstPluginNode` (`Vst3HostLib`) | ℹ️ **Exclusivo do Editor** | Funcionam na pré-escuta em tempo real do Editor via `Vst3Host`, mas são **ignorados na exportação** porque o Decent Sampler não hospeda plugins VST3 dentro de presets. |

### 4.5. Moduladores (`<modulators>`) e MIDI (`<midi>`)

| Elemento / Parâmetro Decent Sampler | Onde Vive no Modelo do Editor | Status Atual | Como Está Implementado / Regra de Sincronização |
| :--- | :--- | :--- | :--- |
| `<modulators><lfo ...>` | `AudioStateModel::globalLfos` (`LFO`) | ✅ **Implementado** | Emite `shape` (`sine`, `triangle`, `square`, `saw`), `frequency` e os elementos `<binding>` associados na seção raiz `<modulators>`. |
| `<modulators><envelope ...>` | `AudioStateModel::globalEnvelopes` + `ModRouting` | ✅ **Implementado** | Quando uma rota de modulação usa fonte `Envelope`, emite `<envelope attack="..." decay="..." sustain="..." release="...">` com seu `<binding>` correspondente. |
| `<midi><cc number="...">` | `ModRouting` (quando `sourceType == MidiCC`) | ✅ **Implementado** | Extrai o número do CC (ex: `cc_1` $\to$ `1`) e emite `<cc number="1"><binding .../></cc>` dentro do bloco `<midi>`. |
| Modulação Local de Grupo (`SampleGroup::modRoutings`) | `DsGroupBuilder` | 🐛 **Bug Identificado** | **Inconformidade atual:** `DsGroupBuilder` emite um bloco `<modulation><mod source="..." target="..."/></modulation>` dentro de `<group>`. Essa tag **não existe na especificação do Decent Sampler** (toda modulação no DS deve usar `<modulators>` ou `<midi>` na raiz apontando para o índice do grupo). Precisa ser refatorado para o bloco raiz `<modulators>`. |

### 4.6. Interface Gráfica (`<ui>`) e Componentes Visuais

| Elemento / Parâmetro Decent Sampler | Onde Vive no Modelo do Editor | Status Atual | Como Está Implementado / Regra de Sincronização |
| :--- | :--- | :--- | :--- |
| `<ui width="812" height="375" bgImage="...">` | `UiStateModel` + `DsNativeCanvas` + `BundleExporter` | ✅ **Implementado** | `DsNativeCanvas` replica a janela do player Decent Sampler em Edit/Live Mode; `BundleExporter` empacota `bgImage` personalizado ou rasteriza o painel via `OffscreenSdfRenderer`. |
| `<tab name="...">` | `UiStateModel::tabs` (`UiTab`) | ⚠️ **Parcial** | `DsUiBuilder` emite `<tab name="main">` com suporte a múltiplos `<binding>` por controle (`UiComponent::bindings`). |
| `<labeled-knob ...>` | `UiKnob` (sem `filmstripPath`) | ✅ **Implementado** | Emite coordenadas, `value`, `label` e múltiplos `<binding>` via `UiComponent::bindings`. |
| `<control style="custom_skin_..." ...>` | `UiKnob` / `UiSlider` (com `filmstripPath`) | ✅ **Implementado** | `DsUiBuilder` emite `<control customSkinImage=...>` e `BundleExporter` empacota os filmstrips tanto de `UiKnob` quanto de `UiSlider`. |
| `<slider ...>` | `UiSlider` (sem `filmstripPath`) | ✅ **Implementado** | Emite `style="linear_vertical"` ou `"linear_horizontal"`, coordenadas, `value` e `<binding>`. |
| `<button ...><state .../></button>` | `UiButton` | ✅ **Implementado** | Emite `<button>` com estados `"Off"`/`"On"`; `BundleExporter` coleta e empacota `imagePathOn` e `imagePathOff`. |
| `<label ...>` | `UiLabel` | ✅ **Implementado** | Emite texto, coordenadas, `textSize` e `textColor` em formato `AARRGGBB`. |
| `<menu ...><option .../></menu>` | `UiMenu` | ✅ **Implementado** | Emite `<menu>` com a lista de `<option name="...">` e bindings configurados. |
| `<xy-pad ...>` | `UiXYPad` | ✅ **Implementado** | Emite `<xy-pad>` e suporta múltiplos `<binding>` independentes. |
| `<image ...>` e `<multi-frame-image ...>` | `UiImage` e `UiMultiFrameImage` | ✅ **Implementado** | `DsUiBuilder` normaliza caminhos relativos para bundles e `BundleExporter` empacota ambas as imagens no arquivo ZIP. |
| `<rectangle ...>` | `UiShape` (`Rectangle`) | ✅ **Implementado** | Além de ser desenhado no `background.png`, emite `<rectangle>` com `fillColor` no XML. |
| `<keyboard><color .../></keyboard>` | `UiStateModel::keyZones` + `Zone::keyswitchNote` | ✅ **Implementado** | Emite faixas `<color loNote="..." hiNote="..." color="..."/>` para regiões definidas pelo usuário e adiciona destaque automático para teclas de Keyswitch. |

---

## 5. Checklist de Governança para Futuras Implementações e Correções

Sempre que um desenvolvedor for alterar o modelo, criar um novo efeito ou corrigir a exportação, deve responder a estas 4 perguntas obrigatórias:

1. **Paridade entre Pré-escuta e Exportação:**
   - *"O que o usuário ouve ao tocar uma nota dentro do Editor (`AudioGraphBuilder` + `AudioEngine`) corresponde matematicamente ao que o XML gerado por `DecentSamplerTranspiler` produzirá no plugin oficial?"*
2. **Proibição Absoluta de Caminhos Locais no `.dsbundle`:**
   - *"Se este recurso usa um arquivo externo (amostra WAV, Wavetable, Impulse Response de Reverb, Filmstrip de Knob/Slider, Imagem de Botão ou Imagem de UI), o `BundleExporter` está coletando esse arquivo, gerando um nome relativo seguro (`Images/...` ou `Samples/...`) e gravando o arquivo dentro do ZIP?"*
3. **Respeito às Unidades do Decent Sampler:**
   - *"Os volumes estão usando o sufixo `'dB'` (ou `levelUnit='decibels'` no efeito de ganho)? As cores estão no formato de 8 dígitos `'AARRGGBB'` sem `'#'`? Os índices de efeitos (`effect[N]`) estão sendo calculados por `DsEffectBuilder::getEffectPosition` levando em conta bandas de EQ e nós em bypass?"*
4. **Pureza e Imutabilidade do Transpiler:**
   - *"O código de exportação recebe `const ProjectManager*` e apenas lê o estado, sem jamais modificar o projeto do usuário durante a exportação?"*

---

## 6. Estado Atual da Migração Arquitetural (v2)

Itens já concluídos e verificados na arquitetura atual:
1. **`DsGroupBuilder` (`<oscillator waveform="...">` + `<tags>` raiz):** Corrigido e em conformidade com Decent Sampler.
2. **`BundleExporter` Completo:** Empacota `irPath`, `wavetableFile`, `UiKnob::filmstripPath`, `UiSlider::filmstripPath`, `UiButton::imagePathOn/Off`, `UiImage::imagePath`, `UiMultiFrameImage::imagePath` e custom `bgImage`.
3. **Sistema Modular de Nós + `<buses>` Nativos + Compressor DS 1.43.3:** `GraphCompiler` compila grafos com `MasterOutputNode`, `AuxOutputNode`, `SubgraphNode`, `BusNode` (`busVolume` linear), `CompressorNode`, 12 outros nós FX e 6 nós moduladores/roteamento, com round-trip XML via `DsPresetImporter`.

*Last verified: 2026-11-29*
