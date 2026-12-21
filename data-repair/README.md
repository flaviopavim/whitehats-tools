# WhiteHats Data Repair

Recuperação de dados, ferramentas de disco/partição e gerenciamento de arquivos para Windows.
100% C++ (Win32 + MSYS2 g++), sem dependências em tempo de execução.

Idiomas: English (padrão), Português, Español, 日本語, 中文. O idioma é detectado pelo Windows
(pt-BR → Português) e pode ser trocado na barra lateral (o app reinicia). O instalador também
escolhe o idioma sozinho (`/LANG=pt|en|es|ja|zh` força um).

## Estrutura

| Pasta | Conteúdo |
|---|---|
| `src/` | Motor (headers `.h`), `gui.cpp` (interface), `cli.cpp` (linha de comando) |
| `src/health.h`, `usbtools.h`, `phone.h`, `gui_storage.h` | Saúde/SMART, varredura de superfície, resgate, pendrive/cartão, celular (WPD) e as páginas correspondentes |
| `src/backup.h`, `src/backup_gui.cpp` | WhiteHats Backup (motor + interface de bandeja) |
| `installer/` | `setup.cpp` + `setup.rc` — instalador/desinstalador |
| `lang/` | Traduções `en/es/ja/zh.lang` (`chave<TAB>valor`; a chave é o texto em português) |
| `res/` | Ícone (do projeto whitehats), manifesto, recursos |
| `tests/selftest.cpp` | Testes (`recover.exe selftest`) |
| `bin/`, `dist/` | Saída do build |

## Compilar

Requer MSYS2 ucrt64 (`pacman -S mingw-w64-ucrt-x86_64-gcc`). Rode `build.bat`:
gera `bin\WhiteHatsDataRepair.exe`, `bin\recover.exe` (roda o selftest) e `dist\WhiteHatsDataRepair-Setup.exe`.

## Recursos

**Recuperação** — varredura rápida (NTFS $MFT, FAT32/exFAT, Lixeira) e profunda (assinaturas: imagens, vídeos
mp4/mov/mkv/avi/wmv/flv/ts, documentos, áudio, compactados, bancos…) com filtros por unidade, pasta, tipo e chance;
fontes: unidade, imagem de disco, partição escolhida e **cópias de sombra (VSS)** — úteis em SSD com TRIM.

**Discos e partições** — mapa de discos (HD/SSD/NVMe/pendrive), partições ocultas/EFI, busca de partições perdidas,
setor zero (MBR/GPT) com backup/restauração/reparo, imagem de disco com SHA-256 (.img/.vhd), particionador (criar, formatar,
excluir, letra). Toda escrita faz backup, pede confirmação digitada e confere depois.

**Saúde e reparo de armazenamento** — *Saúde e diagnóstico*: SMART (SATA/ATA) e log de saúde NVMe com veredito,
teste de velocidade (sequencial início/meio/fim + 4K aleatório) e **varredura de superfície** só-leitura com mapa
colorido, setores ilegíveis (LBA) e relatório; "isolar setores ruins" via `chkdsk /r`. *Resgate de disco*: cópia
tipo ddrescue em várias passadas (blocos grandes → 64 KiB → setor a setor com novas tentativas) com arquivo de mapa
para parar/continuar; a imagem abre em Recuperação de arquivos. *Pendrives e cartões*: remove o "vírus de atalho"
(mostra arquivos escondidos e lista atalhos suspeitos), **teste de capacidade falsa**, chkdsk (verificar/corrigir/
isolar setores) e remoção do atributo somente leitura do disco. *Celulares e tablets* (MTP/WPD): armazenamento,
bateria, navegar pastas, copiar selecionados e backup completo (repetível: só copia o que falta).

**Gerenciar arquivos** — limpeza de temporários/caches (usuário, Windows, Update, navegadores, shaders, apps, dev, logs,
Lixeira, Windows.old…); **duplicados** (SHA-256/nome+tamanho/nome) e **imagens e vídeos semelhantes** (hash perceptual
+ resolução/duração/bitrate; mantém por padrão a de maior qualidade, marca as menores para a Lixeira, você pode
alterar) — ou compare pastas: mantenha a cópia da pasta indicada (ex.: o backup) e apague as coincidências da outra, ou o contrário —, com filtros de pasta/tipo/extensão/tamanho/data e prévia; ferramentas: arquivos grandes/antigos/vazios,
pastas mais pesadas, estatísticas por extensão, organizar por tipo/data, renomear em lote, exportar CSV.
Nada é apagado de vez: vai para a Lixeira.

## WhiteHats Backup (backups agendados)

`WhiteHatsBackup.exe` roda em segundo plano na bandeja, inicia com o Windows (desligável em Configurações) e
executa **várias tarefas** de backup. Cada tarefa define origem, destino e frequência (a cada N minutos/horas/dias,
ou todo dia em um horário). Cada execução cria na pasta de destino uma pasta nova no formato
`nome da origem - AAAA-MM-DD-HH-MM-SS` (ex.: `Fotos - 2026-12-17-16-21-56`), copiada primeiro como `.partial`
e renomeada só quando termina. Opções por tarefa: manter só os N backups mais recentes (apaga os mais antigos
após um backup bem-sucedido; 0 = manter todos) e pular o backup agendado se nada mudou. Recusa destino dentro da origem.
Execuções perdidas (PC desligado) rodam assim que o programa abre. Configuração e log em `%APPDATA%\WhiteHatsBackup`.
Fechar a janela mantém o programa na bandeja; para sair use o menu do ícone › Sair.

## Linha de comando

`recover drives | disks | layout | findparts | scan | recover | shadows | selftest`
(`recover scan SH:<n>:<letra>` varre uma cópia de sombra).

## Instalador

`WhiteHatsDataRepair-Setup.exe` — opções: `/S` (silencioso), `/D=pasta`, `/nodesktop`, `/LANG=xx`;
`uninstall.exe /uninstall [/S]` remove. Seus arquivos recuperados e backups não são apagados.

## Limites (honestos)

- Backups são cópias completas a cada execução (sem incremental/compactação); arquivos abertos/bloqueados pelo Windows podem falhar e são listados no log.

- Em SSD com TRIM, arquivos apagados costumam estar zerados; prefira cópias de sombra e não grave nada no disco.
- MP4/MOV sem o índice (`moov`) são marcados com chance baixa; **não há reparo** (tipo untrunc).
- O particionador não redimensiona partições.
- Celular: o Windows só expõe arquivos existentes por MTP — **não dá para recuperar apagados do aparelho** por USB
  (se estavam no cartão SD, retire o cartão e use a Recuperação de arquivos). Backup de apps/SMS não é coberto.
- SMART/NVMe: pendrives, cartões e muitos adaptadores USB não expõem SMART; nesses casos use varredura e velocidade.
  Setores ruins só são "isolados" no nível do sistema de arquivos (chkdsk); remapeamento interno é do firmware do disco.
- A leitura/escrita em disco físico, SMART e chkdsk foram escritas mas não testadas ao vivo (sessão sem admin); a
  listagem/navegação WPD foi testada em leitura num armazenamento externo (não num celular).
- Semelhantes usam miniaturas do Windows: vídeos/HEIC/WebP sem codec instalado são ignorados (o app informa quantos).
- Operações que exigem administrador (disco físico, formatar, VSS) foram escritas mas não puderam ser testadas ao vivo
  na máquina de desenvolvimento (sessão sem admin). O selftest (130 verificações) cobre o motor.
- Traduções de mensagens longas podem estar incompletas; trechos sem tradução aparecem em português.
  Para ajustar, edite `lang\<código>.lang` ao lado do exe (tem prioridade sobre o embutido).

## Partições: explorar, backup/espelho e conversão

- **Explorar partições**: reconhece NTFS, exFAT, FAT12/16/32, BitLocker, ReFS, ext2/3/4, Btrfs, XFS, F2FS, EROFS,
  SquashFS, LUKS, swap, LVM2, RAID (mdadm), HFS+, APFS, ISO9660, JFS, ReiserFS, ZFS e RAW (com entropia).
  ext2/3/4 têm leitor próprio somente leitura (navegar e extrair para o Windows). Funciona em discos e em arquivos de imagem.
- **Backup e espelho**: partição/disco → imagem (.img ou .vhd fixo), imagem → partição/disco, e espelho direto
  partição→partição ou disco→disco, com conferência por SHA-256, setores ruins tolerados (zerados e registrados) e
  trava/desmonta os volumes do destino. O disco do Windows nunca é aceito como destino.
- **Conversor**: MBR ⇄ GPT (só a tabela, com backup), FAT/FAT32 → NTFS (convert.exe) e .img ⇄ .vhd.
- Nomes ilegíveis (CJK/lixo, comum em SSDs do Steam/Linux) são filtrados e o sistema de arquivos real é mostrado.

Limites: gravações em disco, bloqueio de volumes e convert.exe só foram testados em imagens (a sessão de desenvolvimento
não era administradora). O NTFS não é redimensionado ao espelhar para um destino maior. Btrfs/XFS/F2FS são só reconhecidos.

- **Recuperação de arquivos**: os resultados agora têm árvore de pastas (como estavam no disco, com contagem de arquivos); clique numa pasta para ver o conteúdo dela e das subpastas. Arquivos achados pela varredura profunda não têm pasta original e ficam agrupados por tipo em “(varredura profunda)”.
- A árvore tem caixas de seleção: marque pastas inteiras (inclui subpastas) e use “Recuperar selecionados”; linhas selecionadas na lista também entram.
- **Varredura profunda em NTFS** agora começa procurando registros MFT antigos pelo volume (restos de MFT após formatação rápida, reinstalação ou $MFT movida): esses arquivos voltam com nome e pasta originais. Depois vem a busca por assinatura. Selftest: 136 verificações.
- Em NTFS, arquivos achados por assinatura que começam num cluster conhecido da MFT (existente ou antiga) recebem o **nome e a pasta originais** e entram na árvore de pastas. Selftest: 138 verificações.
- **Arquivos fragmentados**: a varredura profunda por assinatura agora lê o espaço livre como um fluxo contínuo, saltando clusters que pertencem a arquivos atuais; o arquivo é montado com os trechos reais (vários extents) e marcado como fragmentado. Só vale quando os pedaços estão em ordem; formatos sem estrutura validável (heurísticos) continuam contíguos. Selftest: 142 verificações.
- **Reparar vídeos** (MP4/MOV sem `moov`): reconstrói o índice de vídeos H.264/H.265 usando um vídeo bom da mesma câmera como referência (codec, resolução, fps); repara um arquivo ou todos de uma pasta; o original não é alterado. O áudio também é recuperado quando a referência tem áudio: separado pelo padrão de início de quadro da referência (PCM/G.711 exatos; AAC experimental, só testado com dados sintéticos). Selftest: 152 verificações.
- Filtros da recuperação reorganizados em uma barra: busca, tipo, chance mínima, tamanho mínimo, origem e “Limpar filtros”.
- **Discos e partições**: cada partição mostra de qual HD/SSD/NVMe é (modelo e tipo), o formato (NTFS, FAT32, ext4…), o rótulo e quanto está usado/livre.
- **Backup e espelho**: novo modo *Pasta ou unidade → outra pasta ou unidade* (espelho de arquivos): copia só o que mudou, opcionalmente confere por SHA-256, tolera setores ilegíveis e, no modo espelho, **move** para `_removidos_<data>` o que não existe mais na origem (nada é apagado). Recusa destino dentro da origem e vice-versa.
- **Particionador interativo**: mapa colorido do disco “agora” e “depois de aplicar” (usado/livre dentro de cada partição, espaço livre hachurado), arrastar a borda direita para redimensionar ou digitar o tamanho (MB/GB, com barra deslizante), criar, excluir, formatar e mudar letra **na teoria**, lista de alterações pendentes, desfazer/descartar e o botão **Aplicar** (confirmação digitada, backup da tabela, conferência depois, barra de progresso). NTFS é encolhido/estendido junto (FSCTL_SHRINK/EXTEND_VOLUME); Linux e partições vazias só mudam a tabela; FAT/exFAT/BitLocker/ReFS não são redimensionados. Só a borda direita se move (sem mover partições). O disco do Windows fica bloqueado.
- **Reparar arquivos**: ZIP (inclui DOCX/XLSX/APK/JAR/EPUB: refaz o índice, salva parciais, detecta CRC ruim), RAR 4/5 (refaz cabeçalhos e descarta o trecho cortado — só nível de cabeçalho, não refaz dados corrompidos nem usa registro de recuperação), JPEG (remove lixo, fecha arquivo cortado, refaz cabeçalho perdido com foto de referência da mesma câmera, extrai a miniatura EXIF), PNG (CRCs, blocos, linhas faltantes), GIF, BMP e imagens de disco **ISO/IMG/BIN** (completa o tamanho, converte CD bruto de 2352 bytes, extrai arquivos de ISO 9660/Joliet/UDF mesmo cortados). Também em lote por pasta. Sempre grava uma cópia.
- **CD, DVD e Blu-ray**: resgate setor a setor estilo ddrescue (3 passadas, tentativas por setor, mapa `.mapa` para parar e continuar, lista de áreas ilegíveis, SHA-256), cópia de arquivos com leitura tolerante, CD de áudio → WAV, e mesma ferramenta para disquete e outras mídias removíveis. Não quebra proteção de cópia. Os caminhos que dependem de leitor/admin (IOCTLs ópticos, FSCTL) não puderam ser testados ao vivo; o motor de resgate e de imagem foi testado com arquivos. Selftest: 242 verificações.
