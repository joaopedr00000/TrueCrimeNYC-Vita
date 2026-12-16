# True Crime - New York City no PS Vita

O código do port fica em [platform/vita/b01](platform/vita/b01/). As branches
`main` e `vita/b01-memory-probe` recebem os mesmos commits. Os workflows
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

## B34 em andamento

- [x] Localizar falhas de cor nos menus e geometria incompleta da cidade.
- [x] Criar fundo independente de 960 × 544 em `boot_skyline.h`.
- [x] Separar fundo e controles. Manter cenas 3D nas missões e oferecer o
  fundo animado experimental em `city-menu.enable`.
- [x] Corrigir formato, transparência e filtragem de letras e ícones.
- [x] Aproveitar a RAM livre para leituras repetidas do disco com limite,
  estatísticas e descarte sob pressão. Excluir saves e partições mutáveis.
- [ ] Verificar título, Start, seleção, placa, cancelamento, transição
  para INTRO.exm, personagem e HUD. Conferir o VPK e os dois workflows.
- [ ] Validar no Vita real com log, foto do menu e tempo de quadro.

## Prioridades após a B34

1. **Estabilidade e controles**. Medir o pico de RAM e CDRAM na entrada,
   ao trocar de área e depois de voltar ao menu. Testar continuar jogo,
   salvar e carregar após reiniciar. Tratar as classes realmente usadas
   de NtSetInformationFile (ordinal 226). Revisar repetição das teclas
   e as funções sem equivalente físico no Vita.
2. **CPU**. Comparar os mesmos trechos, sempre separando menu e missão.
   Medir lógica, streaming, preparação de comandos e sincronização GXM.
   Investigar o custo da tradução de memória e das chamadas indiretas.
   Evitar reenvio de malhas estáticas, agrupar draws e testar cache de
   vértices com invalidação. Paralelizar só trabalho independente.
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
  `git push origin HEAD:refs/heads/vita/b01-memory-probe HEAD:refs/heads/main`.
  Confirmar os dois hashes com `git ls-remote --heads origin`.

### Continuação da B34

A B34 mantém o título e o ID da B33. O arquivo `city-menu.enable` ao
lado do XBE seleciona o cenário animado experimental. Sem esse arquivo,
o caminho GXM usa uma ilustração estável e os controles originais.
Ao carregar a missão, o desenho 3D normal retorna. A interface usa
texturas alinhadas com canais expandidos e posições arredondadas.
O cache de disco reserva até 192 blocos de 64 KiB sob demanda. Verificar
`ram_cache_bytes`, `hits` e `misses` no log `boot-b34.log` antes de alterar
esse limite. Se houver poucas reutilizações, avaliar um índice por arquivo
e leituras antecipadas, medindo também o custo em RAM.
