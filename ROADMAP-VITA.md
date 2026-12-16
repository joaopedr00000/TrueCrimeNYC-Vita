# True Crime - New York City no PS Vita

O código do port fica em [platform/vita/b01](platform/vita/b01/). As branches
`main`, `vita/b01-memory-probe` e `vita-b36-performance` recebem os mesmos commits. Os workflows
rodam na segunda. Manter o título **True Crime - New York City** e o ID
`TCNYC0030` para instalar sobre a versão anterior.

## Histórico verificável

| Versão | Entregue | Limites dos testes |
| --- | --- | --- |
| [B30](platform/vita/b01/B30.md) | Inicialização NTSC, entrada, salvamento, leitura assíncrona, controles e geometria estática parcial | O usuário chegou à abertura no Vita a cerca de 1 FPS |
| [B31](platform/vita/b01/B31.md) | Leitura em blocos de 64 KiB, pilhas sob demanda, progresso e correção de alinhamento ARM | Menu no Vita3K |
| [B32](platform/vita/b01/B32.md) | Medições por etapa, redução da rasterização na CPU e reaproveitamento do cenário | No log do console a 500 MHz, 237 quadros da missão após a transição deram cerca de 2,16 FPS. Média de 120 ms preparando a cena e 164 ms desenhando |
| [B33](platform/vita/b01/B33.md) | GXM a 960 × 544, malhas animadas com quatro pesos, texturas P8 e DXT, projeção ampla, HUD proporcional, cache de texturas e fundo do menu | Personagem e primeira missão visíveis no Vita3K. O usuário relata artefatos no menu. Faltam números da B33 no aparelho |

Referências para comparação no Git são `620120b` para a B32,
`45f8869` para o primeiro GXM, `26cb593` para otimizações e
`d0e4648` para o título correto na B33. O ARM recompilado e os arquivos
do disco são privados. Os Actions publicam apenas ferramentas, testes
e objetos abertos. Um workflow verde não comprova FPS no aparelho.

## B34 a B38

| Versão | Mudança |
| --- | --- |
| B34 | Cache de leitura de até 12 MiB e correções de interface. O fundo alternativo desta experiência foi removido na B35. |
| B35 | `ec2faf8` restaura o cenário do Xbox. `bfa338f` preserva materiais opacos e diferencia as passagens com transparência. Manter o cenário, os menus e os recursos originais em todas as versões futuras. |
| B36 | `678dc9d` combina os dois ramos de otimização. Cache de até 4 MiB ao entrar em missão, redução sob pressão, reaproveitamento de vértices e limites de CDRAM. |
| B37 | `2f4aeb9` adiciona o touchpad traseiro e corrige os centros dos analógicos. Referência para medir o desempenho. |
| B38 | `6ccc5d5` grava texturas P8 em ordem sequencial, elimina divisões na ordenação dos blocos DXT e expande linhas da interface com operações inteiras. |

## B40 CPU/HUD experimental

Revisão de CPU/HUD: reutiliza a validação do mapeamento de textura dentro de cada submissão, divide o skinning de lotes grandes entre auxiliares disponíveis (RAM, sem chamadas GXM nos workers), aceita sprites inclinados em missão e quadriláteros inline XYZRHW com formato validado. Não substitui a mira por um desenho artificial. Os alvos secundários e outras primitivas do HUD ainda podem exigir implementação. Ganho e correção visual precisam ser medidos no aparelho.

## B40 experimental

O log B39 do Vita a 500 MHz mostrou 269 quadros nas janelas com
`swap` de 320 a 576. A média ponderada foi de 219 ms por quadro
(4,57 FPS), com 88,6 ms na preparação da cena, 44,5 ms no desenho e
0,17 ms na apresentação. A meta de 15 FPS exige 66,7 ms no total.

- `cb32a4c` acelera acessos da engine às páginas mapeadas. Mantém a
  validação para cruzamento de páginas, dispositivos e falhas. A compilação
  privada incremental usa -O2 nas unidades 12, 13, 25–28, 36, 37 e 48–51.
  As demais preservam os objetos da B39. A compilação limpa usa -O2 por padrão.
- `1ac03fa` e `2f0d5e2` reaproveitam malhas estáticas com comparação de
  todos os bytes e da escala UV. O cache usa até 17,1 MiB de RAM e deixa
  uma margem de 32 MiB ao pedir novos blocos. Malhas animadas seguem
  recalculadas a cada quadro.
- `353931c` reduz colisões no cache de texturas GXM. `435faaa` evita cópias
  na leitura dos programas de vértices e divisões na normalização.
- `d5396da` e `e4190e9` recuperam a faixa de 544 vértices do céu e
  sprites inclinados do menu original. Conferir visualmente no console.
- `0dc31c1` corrige a prioridade rejeitada pelo Vita (0x80028023).
  A saída de efeitos precisa de confirmação. Música e vozes seguem pendentes.

Instalar sobre a B39 após copiar a pasta de saves. Comparar o mesmo
trecho de Intro.exm em `ux0:data/TrueCrimeNYC/boot-b40.log`. Registrar
`perf`, `mesh_hits`, `mesh_misses`, `reused_vertices`, `mesh_bytes`,
`gpu_dropped` e `memory`. Os contadores de malha são cumulativos.
Comparar as diferenças entre amostras. Conferir se a troca de área
atualiza texturas e objetos e se o personagem continua visível.
Próximo passo após o teste no aparelho é separar o tempo da lógica de
jogo do custo de envio de comandos e medir o efeito do código ARM maior.

## B39 experimental

O pacote de teste da B39 foi compilado com o código em `611c78e`, os módulos
ARM privados do Xbox usados na B38 e a libvita2d fixada na B33. Preserva
`TCNYC0030`. Salvar uma cópia de `partitions/` antes da instalação.

- `5080c8d` restaura a repetição da textura em malhas estáticas como as
  grades. O programa de vértices do Xbox multiplica as coordenadas pelo
  valor do material em c179.z. A geometria e a transparência são preservadas.
- `68d9046` reproduz eventos do banco Globals com até seis vozes mono,
  reamostradas para a saída estéreo de 48 kHz. Usa os arquivos originais
  `Data/Sounds/Globals.sdb` e `Data/Sounds/Globals.xwb`. O teste local leu
  as 196 entradas e obteve amostras diferentes de zero em 193, incluindo
  navegação, confirmação e transição. Falta testar a saída no console.
- `a109683` informa o formato panorâmico ao Xbox no caminho GXM e amplia
  máscaras, faixas e efeitos de tela inteira para 960 × 544. Ícones e
  letras mantêm escala uniforme. A projeção leva em conta a escala da câmera.
- `611c78e` agrupa faixas de triângulos consecutivas com a mesma textura,
  matriz e escrita de profundidade. Reduz mensagens repetidas e limita
  a reserva GXM a 80 MiB. O trecho disponível do log B38 indicava CPU a
  500 MHz, saída GXM a 960 × 544, reserva de 88 MiB e zero CDRAM livre
  após inicializar. A resolução de 640 × 480 do Xbox é a superfície de
  origem. O trecho não inclui medições de tempo de quadro em missão.

Para testar o som, navegar no menu e confirmar uma opção. Em
`ux0:data/TrueCrimeNYC/boot-b39.log`, verificar `audio_bank=196`, porta
não negativa, crescimento de `audio_played` e `audio_buffers`, e
`audio_error=00000000`. A mensagem `xbox_dsound_unavailable` descreve
a API antiga. O mixer usa a saída nativa do Vita. Para isolar uma falha,
criar `audio.disable` ao lado do XBE e reiniciar. Remover para reativar.

Também fazem parte da B39 as correções abaixo.

- `98b8132` evita uma espera adicional em quadros GXM que já passaram por
  uma atualização do painel. As esperas explícitas do Xbox continuam ativas.
  A validação de memória cobre a faixa de comandos utilizada.
- `1e090ab` decodifica a camada de cor e luzes aditivas enviadas pelo Xbox
  em pacotes NV097 0x1818. O cenário fica separado da interface. O código
  agrupa partículas da mesma cor e evita repetir estados de profundidade.
  Um quadro de referência contém uma camada e 640 quadriláteros reconhecidos.
  A mistura de cores é aproximada. Céu, reflexos e composição de alvos
  secundários continuam pendentes de comparação visual.
- `eb66ebd` divide conversões de texturas DXT, P8 e interface a partir de
  64 KiB. A tarefa chamadora também trabalha. Lotes de 128 e 256 KiB podem
  usar três e quatro núcleos, respectivamente, conforme a disponibilidade.
  Cada tarefa escreve uma região separada e termina antes do envio ao GXM.
  A lógica do Xbox continua serializada para proteger a memória compartilhada.

### CapUnlocker e medição

As tarefas de textura verificam a afinidade efetiva ao iniciar. Com o
CapUnlocker ativo, o núcleo 3 pode participar automaticamente. Se o sistema
recusar a afinidade, a conversão continua com as tarefas restantes. O arquivo
`core4.enable` só altera a máscara das antigas tarefas do Xbox. Ele é
dispensável para as conversões paralelas. A reserva adicional de RAM do
DMR continua opcional e separada.

- Ler `texture_worker_mask` em hexadecimal. O bit 0x8 indica uma tarefa
  confirmada no quarto núcleo. Um aumento de `jobs_cpu3` confirma trabalho.
  Os contadores excluem a tarefa chamadora e não medem ocupação em porcentagem.
- Comparar as variações de `join_total_us` e `batches` entre amostras.
  Se houver muitas esperas, medir outros limites de tamanho. Monitorar
  `texture_hits`, `texture_uploads`, `fx`, `gpu_dropped` e `fence_us` por
  quadro amostrado. `fence_us` já integra o tempo de desenho ou apresentação.
- Testes locais com chamadas de sistema simuladas cobriram 4.000 lotes com
  zero a três auxiliares e falha parcial de afinidade. Os dois workflows do
  commit `eb66ebd` passaram. Esses testes não medem o ganho no Vita.
- [ ] Comparar a mesma cena com e sem o quarto núcleo e com conversão serial.
  Medir tempos médios e piores quadros, uso por núcleo e liberações de cache.
- [ ] Validar as cores e a animação no menu, incluindo transições e retorno.
  Conferir o primeiro quadro após abrir uma missão e após salvar.

## Controles desde a B37

Com a tela voltada para o jogador, o painel traseiro aceita toques simultâneos.

| Área traseira | Esquerda | Direita |
| --- | --- | --- |
| Superior | Branco | Preto |
| Inferior | Clique do analógico esquerdo (L3) | Clique do analógico direito (R3) |

A faixa central é neutra. Cruz, círculo, quadrado e triângulo correspondem
a A, B, X e Y. L e R acionam os gatilhos. Select envia Back. Os direcionais
e Start mantêm suas funções.

## Próxima medição no Vita

A B39 passou nos testes sintéticos locais, na compilação ARM e na
verificação de integridade do VPK. O jogo não foi executado no emulador
nem no console para esta compilação.

- [ ] Conferir o som no menu e em missão, o tamanho dos elos das grades,
  as bordas dos efeitos de tela e a proporção do HUD.
- [ ] Medir `merged_strips`, `gpu_draws`, `gpu_dropped` e `free_cdram`.
- [ ] Verificar menu, placa, cancelamento, primeira missão, personagem e HUD.
- [ ] Testar cada região traseira, dois toques, soltura e repouso dos analógicos.
- [ ] Comparar `boot-b38.log` e `boot-b39.log` na mesma cena e frequência.
  A meta inicial de 15 FPS exige média de até 66,7 ms por quadro.
  Priorizar a etapa mais lenta. Registrar quedas e picos de memória.

## Prioridades após a B40

1. **Estabilidade e controles**. Medir o pico de RAM e CDRAM na entrada,
   ao trocar de área e depois de voltar ao menu. Testar continuar jogo,
   salvar e carregar após reiniciar. Tratar as classes realmente usadas
   de NtSetInformationFile (ordinal 226). Revisar repetição das teclas
   e toques acidentais nas bordas do painel traseiro.
2. **CPU**. Comparar os mesmos trechos, sempre separando menu e missão.
   Medir lógica, streaming, preparação de comandos e sincronização GXM.
   Investigar o custo da tradução de memória e das chamadas indiretas.
   Evitar reenvio de malhas estáticas, agrupar draws e testar cache de
   vértices com invalidação. Medir o custo das conversões paralelas e estudar preparação independente de vértices.
3. **Gráficos**. Reproduzir o fundo animado sem edifícios vazios, corrigir
   descarte de faces, transparência, iluminação aditiva, sombras, minimapa
   e alvos secundários. Validar as texturas de veículos e NPCs. Investigar
   os avisos de memória e filtro do Vita3K. Avaliar skinning em shader
   se houver ganhos medidos. Preservar a resolução nativa e proporção.
4. **Áudio e vídeos**. Implementar diálogos e música WMA, demais bancos,
   volume e posicionamento dos sons. Testar sincronismo e conversão local
   dos quatro vídeos de abertura que ainda são pulados.
5. **Jogabilidade**. Testar combate, missões, trânsito, interiores e
   streaming entre bairros. Validar save após cada etapa. A campanha
   completa e 30 FPS são objetivos ainda sem comprovação.
6. **Distribuição**. Automatizar a compilação privada com o XBE do usuário.
   Não publicar conteúdo do disco, saves, executáveis ou código gerado.
   Documentar dependências e licenças antes de distribuir qualquer pacote.

## Como retomar

- Usar os comandos em [B30](platform/vita/b01/B30.md) e a libvita2d
  fixada em [B33](platform/vita/b01/B33.md). VitaSDK e libvita2d bastam
  para o caminho GXM padrão. O modo vitaGL é opcional e requer
  libshacccg.suprx do console. vkvita só se aplica a Vulkan ou SDL3 GPU
  e tem licença GPL-3.0-ou-posterior. DMR e CapUnlocker são opcionais.
- Verificar o XBE americano com título 41560045 e entrada 00263BC5.
  Preservar `ux0:data/TrueCrimeNYC/default.xbe`, `Data/` e o backup de
  `partitions/`. O arquivo `cpu.enable` seleciona o renderizador alternativo.
- Para cada build, executar os testes em `.github/workflows/vita-b01.yml`
  e `vita-b06-local-link.yml`. Verificar a integridade do VPK, os campos
  TITLE, STITLE e TITLE_ID e o boot em emulador antes de testar no aparelho.
- Coletar `boot-bNN.log` na mesma pasta com 30 segundos de menu e
  30 segundos de missão. Comparar `cpu_mhz`, `renderer`, `free_user`,
  `free_cdram`, `arena_bytes`, `gpu_dropped`, `skin_vertices`,
  `mission_open` e `perf`. FPS é `fps_x10 / 10`. Os tempos são médias
  em microssegundos. Comparar quadros do mesmo trecho e excluir cargas.
- Publicar apenas fontes e documentação com
  `git push origin HEAD:refs/heads/vita/b01-memory-probe HEAD:refs/heads/main HEAD:refs/heads/vita-b36-performance`.
  Confirmar os três hashes com `git ls-remote --heads origin`.
