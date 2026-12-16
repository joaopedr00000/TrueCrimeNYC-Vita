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

## Correções em código após a B38

**Sem novo VPK.** Os pacotes B37 e B38 anteriores não incluem estas
mudanças. Antes de distribuir outra versão, medir a eficiência no Vita.
A meta inicial é sustentar 15 FPS na missão, com o menu original e sem
perda de comandos ou texturas.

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

As versões B37 e B38 usam o mesmo ID e os mesmos módulos ARM de jogo
pré-compilados. Testes sintéticos cobrem os controles, a conversão de
texturas, o cache e a ABI. Sem execução dessas duas versões em emulador
ou console. Usar as versões antigas apenas como referência de desempenho.

- [ ] Verificar menu, placa, cancelamento, primeira missão, personagem e HUD.
- [ ] Testar cada região traseira, dois toques, soltura e repouso dos analógicos.
- [ ] Comparar `boot-b37.log` e `boot-b38.log` na mesma cena e frequência.
  A meta inicial de 15 FPS exige média de até 66,7 ms por quadro.
  Priorizar a etapa mais lenta. Registrar quedas e picos de memória.

## Prioridades após a B38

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
4. **Áudio e vídeos**. Implementar vozes, música e efeitos com saída Vita,
   respeitar sincronismo e testar conversão local dos filmes. O áudio
   está desativado e quatro vídeos são pulados.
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
