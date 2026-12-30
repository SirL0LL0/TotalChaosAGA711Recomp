# TotalChaosAGA711Recomp — Total Chaos AGA 7.11 (Amiga, 2008) ricompilato per PC

Note per Claude, iniziate il 15/10/2026. Rispondi in italiano. Commit qui in italiano, brevi, senza prefissi; nel
sottomodulo `m68k-recomp-core` in inglese, come gli altri commit di quel ramo.

## Cos'e'
Port per ricompilazione statica di Total Chaos AGA 7.11 (James Conwell + Team Chaos), nella versione con le nostre
personalizzazioni (niente limite di turni, Load riattivato, italiano). Si parte da **Chaos25Recomp**
(`..\..\ChaosV2.5d\Recomp`, SirL0LL0/Chaos25Recomp): stesso ricompilatore, stesso runner con AmigaOS in C, stessi
strumenti. Leggi il suo CLAUDE.md: meccanismi (narrator, audio.device, layer, semafori, recomp_rts, DosList,
riproduzione delle partite) e lezioni valgono anche qui. Il runner viene da li' e prima ancora da Rock Star Ate My
Hamster Recomp, che emula Paula, CIA e chip custom: servono, perche' questo gioco tocca l'hardware.

- Repository: SirL0LL0/TotalChaosAGA711Recomp, branch `main` (da creare su GitHub: il token di `gh` non e' valido,
  i push vanno col gestore delle credenziali di Windows).
- Sottomoduli: `external/m68k-recomp-core` e `external/recomp-ui` (fork SirL0LL0, branch `amiga`),
  `external/musashi` (kstenerud/Musashi 313ebf1). Stessi commit di Chaos25Recomp.
- `dati_gioco/` e i file del gioco sono ignorati: mai nel repository.

## Dati
- Fonte: `..\TotalChaos711.hdf` (RDB, DH0 FFS, Workbench 3.1 minimo + `TotalChaos/`). E' la versione buona:
  la copia `..\TotalChaosAGAr7` e' piu' vecchia (campioni compressi, liste diverse).
- `python tools/estrai_hdf.py ..\TotalChaos711.hdf dati_gioco` -> `dati_gioco/DH0` e `dati_gioco/DH0.elenco.txt`
  (protezioni, date, commenti).
- Le patch del nostro eseguibile e la traduzione: `..\..\Documenti\Patch_src\patch_totalchaos711.py` e
  `TotalChaos711_italiano/`; riepilogo di tutte le versioni in `..\..\Documenti\Riepilogo_versioni_Chaos.md`.

## Struttura
- `amigarecomp/` — ricompilatore e runner (copiati da Chaos25Recomp al commit 678af20).
- `game/` — `prepara_immagine.py` (programma `Chaos` + `libs/` chunkyfonts, iff, req, z), `hunk_amiga.py`.
- `tools/` — `estrai_hdf.py` piu' gli strumenti di Chaos25Recomp (dis68k, partita.ps1, riproduci.py, finestre.py...),
  da adattare quando ci sara' l'eseguibile.
- `documentazione/analisi.md` — **l'analisi del gioco**: hunk, hardware usato, librerie, cosa manca al runner.

## Build
```
python tools/estrai_hdf.py ..\TotalChaos711.hdf dati_gioco
python game/prepara_immagine.py dati_gioco\DH0\TotalChaos
cmake -S . -B build/cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build/cmake
```
Prove senza finestra: `tools\partita.ps1 -quadri 1500 [-traccia] [-wav x.wav] [-foto "300-3000/300"] [-limite s]`
(i dati li cerca in `TC_DATI`, `dati` accanto all'exe o `dati_gioco\DH0` del repository). CPU: 40 volte un
68000 (68060 a 50 MHz), `AMIGA_CPU` per cambiarla. `TC_ARGOMENTI` per la riga di comando (predefinita `-p -t`).
Partite intere a 8 maghi del computer: `python tools/prove_cpu.py -n 12 -paralleli 4` (opzioni a caso, fine su
`YouHaveWon.HAM8` con `AMIGA_FINE_VITTORIA`, suoni con `AMIGA_LOG_SUONI`, punti di chiamata eseguiti con
`AMIGA_COPERTURA`; dati copiati per processo in `build/prove/dati<k>` perche' il gioco riscrive i suoi elenchi;
riepilogo in `build/prove/riepilogo.md`). Una partita: da 60000 a 430000 quadri, 30-170 s. Nella finestra Tab
tenuto = avanti veloce. `AMIGA_ASL_FILE` risponde all'asl senza finestra; `TC_RAM` sposta RAM:.

## Installazione dal pacchetto di Aminet (in main dal 16/10, prima branch `pacchetto-aminet`)
La release non contiene file del gioco: si parte da `game/strat/TotalChaosAGAr6.lha` di Aminet
(`..\Originali\TotalChaosAGAr6.lha`, 95.779.935 byte, CRC32 793901A5).
- `Chaos --installa <lha>` (game/tc_installa.c): estrae (amiga_lha.c, uguale a 7-Zip), decomprime i 1779
  file Shorten "ajkg" (amiga_shorten.c, uguale a quello che faceva l'Amiga con UnshortenEverything) e applica
  `tc_modifiche.bin` accanto al programma, in TC_DATI o `dati\TotalChaos`. `--installa-originale`: senza.
- `tc_modifiche.bin` = `python tools/crea_modifiche.py <installato originale>`: per i file nostri (Chaos
  con le patch, Catalogs, Help/SpellDescriptions/Tutorials Italiano, ItalianoSpellnames.txt) solo
  differenze o file nuovi; toglie VirginityHandler. Il resto (elenchi, TalkListsDir, HighScores, prefs) lo
  rigenera il gioco: al primo avvio su un'installazione nuova rifa' gli elenchi (le prove a tempi fissi
  sbagliano quel primo avvio).
- Niente piu' chaos_immagine.bin accanto all'exe: game/tc_immagine.c carica libs/ e Chaos dai dati
  (LoadSeg in C) e controlla CHAOS_IMMAGINE_CRC. Le librerie del Workbench (diskfont, iffparse, translator,
  narrator...) sono in C (amiga_iffparse.c, amiga_diskfont.c); il programma resta a $23A000.
- Il gioco installato dell'utente e' `build/cmake/install` (TC_DATI_ORIGINE per far partire le prove da li',
  TC_EXE per provare un'altra build; le prove scrivono in build/<nome della prova>, prove_cpu in build/prove).
  `tools/prova_musica.py` (musica accesa e spenta, o una sequenza di voci con -voci, audio
  in un WAV) e `tools/prova_evidenziazione.py` (i dieci stili di evidenziazione).
- Launcher recomp-ui (game/tc_launcher.c, tc_manuale.c; impostazioni in `impostazioni.ini` accanto all'exe,
  amiga_impostazioni.c): riquadro dove trascinare il pacchetto (con Sfoglia), GIOCA installa in `<exe>/install`
  (segno `install/installato.txt` = CRC del pacchetto e delle modifiche), 13 lingue che scrivono `Language:` in
  Chaos.prefs (il launcher parte in inglese, in italiano se si sceglie Italiano), video/audio, manuale EN/IT,
  "Ripristina tutte le impostazioni" (Chaos.prefs da Chaos.prefs.originale + impostazioni.ini). Prove del
  launcher senza mano: `LNG_SCRIPT` (wait/shot/lang/rom/view/page/click/quit, external/recomp-ui launcher_debug.c).
  Senza `install` accanto all'exe si apre sempre il launcher, anche con --senza-launcher.
- diskfont in C: il nome del font in memoria e' quello chiesto ("ChaosPearl.font"), scritto in dfh_Name come fa
  diskfont. Nel file c'e' "$VER: ...": con quello OpenFont non lo trovava e le voci dei menu uscivano rovinate.
- Paula: i canali accesi/spenti da audio.device contano in DMACON (dmacon_reale in amiga_hw.c); un canale che
  suona senza padrone per 3 s si spegne e lo si scrive (amiga_device.c, canali_orfani).
- `--debug`: registro `<exe>/TotalChaos_debug.log` (ingressi, errori, motivo della chiusura) e le novita' in
  `<exe>/esame/novita.txt` (eventi mai visti, errori, crash, chiusure, suoni saltati, riepilogo a fine sessione)
  e `esame/messaggi.txt`. Il registro si puo' cancellare; **novita.txt lo si legge e poi si svuota**.
  `--traccia` aggiunge ogni chiamata al sistema (8 MB al minuto, il gioco rallenta e l'audio scatta).
  Copertura: `python tools/copertura.py` (TC_BUILD per un'altra cartella di build): cerca tutti i file di
  copertura nel repo (copertura_giocatore.*, copertura.bin delle prove, copertura_serie.* che prove_cpu.py scrive
  per ogni serie) e scrive l'unione in `game/copertura_base.*` (nel repo, per tutti) e accanto all'eseguibile;
  la build (target copertura_base, `copertura.py -base`) unisce game/copertura_base.* a quella della build.
  `prove_cpu.py -mirati`: gli incantesimi mai sentiti piu' frequenti nelle tabelle .prb.
- Shift+F11 (con --debug): debug_dump.txt, debug_memoria.bin e `debug_quadro.bmp` (lo schermo del gioco).
- Partite automatiche nella finestra: `python tools/gioca_da_solo.py` (--debug, 8 maghi del computer, opzioni a
  caso come prove_cpu, avanti veloce fisso; Esc ridà il controllo, chiudere la finestra ferma; a fine partita
  ne parte un'altra). Nel runner: AMIGA_INGRESSI con la finestra = s_auto in amiga_glue.c. La fine partita
  (os_partita_finita) e' lo sfondo delle impostazioni riaperto dopo 3000 quadri, non piu' contato.
- Barre di scorrimento (gadget proporzionali, amiga_intuition.c): manopola trascinata dal punto preso, clic
  fuori = una pagina, PropInfo con CWidth/CHeight/HPotRes/VPotRes/Left/TopBorder come Intuition (prima
  c'era la manopola e lo scorrimento di req.library sbagliava). ActivateGadget rifiuta mentre si tiene un altro
  gadget (req.library riattiva il campo File a ogni messaggio). Prova: `tools/prova_requester.py`.
  La barra resta GFLG_SELECTED finche' e' premuta: req.library ($207C58) la segue in un ciclo con WaitTOF.
- m68k-recomp-core (17/10): DIVU.W con divisore uguale alla parola alta del dividendo e' overflow (prima dava
  quoziente 0): l'elenco del requester ripartiva dall'inizio tenendo premuta la freccia in fondo.
- Requester di file: filtri per cartella in amiga_asl.c (terreni senza #?List.txt, tutorial #?.lha, texture
  del fondo #?BT#?: BT = Battle Terrain).
- Filtri di scala del modello nitido (amiga_video_gl.c, FILTRO_*), scelti nel launcher (GameInfo.filter_labels e
  Settings.filter_index, aggiunti a recomp-ui): pixel netti (predefinito), sharp bilinear (righe tutte uguali a
  scala non intera: 512 righe in 768 pixel davano righe da 1 e da 2), bilineare, bicubico, Lanczos, Scale2x.
- game/tc_pp20.c: i moduli PowerPacker (solo Sounds/MovementMods/Pandora's Box) decompressi sul disco
  all'avvio e dopo l'installazione. game/tc_tutorial.c: nei salvataggi dei tutorial estratti (aggancio
  os_lha_estratto in amiga_dos.c) il primo nome "Yours"/"Player" diventa Player1Name di Chaos.prefs.
- Musica: 106 moduli su ~175 sono OctaMED (MMD1), suonati dal player MED del programma sul CIA-B (con
  exec Cause); i tick del timer CIA di un quadro ora vanno ciascuno al suo istante (timer_cia in
  amiga_device.c, amiga_hw_forza_ora): con >50 tick/s (MED in modo BPM, 19 moduli, es. ChaosTheme18) prima
  partivano tutti insieme. AMIGA_CIA_INSIEME=1 rimette il vecchio modo per confrontare. `tools/analisi_mod.py`.
  Il numero in Music/MusicCount.txt e' il prossimo modulo, poi il gioco lo scala di uno.
- Descrizioni degli incantesimi (q): le creature con Sounds/MovementMods/<nome> suonano il loro modulo (MOD o
  MMD1); "Pandora's Box" e' PowerPacker (PP20) e il gioco non lo sa caricare (muto anche sull'Amiga).
  Clic su Combat/Ranged/Special Combat: lampeggiano le statistiche che quell'attacco colpisce (guida, non bug).
  `tools/prova_descrizioni.py` (-ora per un'altra mano).
- Frasi inglesi scritte nel programma (non nei cataloghi): game/tc_testi_fissi.c le riscrive in memoria in
  italiano (Chaos.prefs all'avvio, menu Lingua dopo; aggancio os_menu_scelto in amiga_intuition.c) se stanno
  nel posto dell'originale. "Yours" dei tutorial e' il nome del mago nel salvataggio del tutorial 6.
- Il font "topaz" del runner (amiga_topaz.h) e' il topaz 8 di AROS (rom/graphics/default_font.c, AROS Public
  License), generato da tools/genera_topaz.py; caratteri 32-255 (Latin-1).
- Launcher: scala in mezzi passi delle 512 righe (GameInfo.scale_labels, aggiunto a recomp-ui: valore k = 256
  righe x k, fino a x4) e 6 forme dello schermo (TV PAL/1084S 4:3, TV NTSC 4:3, multisync a pixel quadrati
  5:4, allargato 16:9 e 16:10, riempi la finestra: ASPETTO_* in amiga_video_gl.h), in tendina.

- Dalla porta in Chaos 2.5d (26/10): DMACON scritto dal programma parte dal valore reale (con i canali accesi da
  audio.device): prima una scrittura che non li toccava li spegneva (in 2.5d il narrator, che spegne e riaccende il
  blitter, restava fermo alla prima frase). Prove senza finestra con stderr a buffer (la traccia era 300 volte piu'
  lenta). Scelte del gioco con i predefiniti di qui: `os_versione_sistema` (40), `os_senza_fast_alta` (0),
  `os_guardia_req_da/a` ($204000-$209000); `copertura_siti.bin` puo' avere 8 byte di testa (inizio e fine).
- Suoni e animazioni (30/12): il gioco lancia JCsound con "run" e poi aspetta che sparisca la porta pubblica
  `ChaosDigitalSoundSubProcess` (voci: `ChaosDigitalSpeechSubProcess`; $26951A, $269570, $2694F8). Le tiene
  `porte_jc` in amiga_device.c finche' il suono dura. Mai mettere gli effetti in fila: il gioco ne lancia alcuni in
  coppia a 2 quadri (Cloak, MaxCombat) e in fila si sentono doppi. `AMIGA_SUONI_IN_FILA=1` = v1.1.0, per
  confrontare; `AMIGA_LOG_SUONI`: `[suono]` la richiesta, `[suona]` la partenza.

## Come si trovano le funzioni che mancano
Il gioco si ferma su `[DISPATCH MISS] $xxxxxx`: guardarlo con
`..\..\ChaosV2.5d\Recomp\build\dis68k.exe build\chaos_immagine.bin 0 <da> <a> 68020`. `prepara_immagine.py`
trova da solo: tabelle jmp/rts-nop dei player, switch SAS/C, prologhi dopo un salto (librerie), lea d16(pc)
dopo un RTS, i ritorni dei bsr all'"apri libreria o fallisci" delle librerie Commodore. Il resto va in
`game/funzioni_scoperte.toml` (con `tools/ingressi_registri.py` per le routine SAS/C a due ingressi).
Gli indirizzi dipendono dall'ordine delle librerie: non togliere librerie dall'immagine (asl c'e' ma non si usa).
Le funzioni di sistema mancanti escono come `[os] manca libreria/Nome (LVO -n)`.
Toolchain come Chaos25Recomp: clang (mingw) + CMake + Ninja in
`C:\Users\lollo\AppData\Local\retcomm\toolchains\cmake-clang-v1\latest\bin` (aggiungila al PATH). SDL2 da
`..\..\..\RAMH traduzione\sdl\SDL2-2.32.2`. Una sola build: `build\cmake`.

## Stato (15/10)
Il gioco ricompilato parte: schermata del titolo HAM8, caricamento, configurazione "Impostazioni Chaos I" a 256
colori in italiano, musica (Protracker sul timer A del CIA-A). Dettagli e cose da fare in
`documentazione/analisi.md` (Stato). Memoria a 32 bit con 128 MB di fast da $08000000 (amiga_hw.h).
Execute e' una piccola shell (List, Sort, Join, Execute di script, Delete, Copy, run...): il gioco si fa gli
elenchi dei file cosi'. Load/Save: il requester e' quello di req.library (ricompilata), poi il gioco usa
`c/lha a` / `c/lha x` con T:ChaosSavedGame: la shell li fa con amiga_lha.c (legge lh0/lh5/lh6/lh7 dei
salvataggi Amiga, scrive lh0). asl.library e' in C: AslRequest (terreni, sfondi, tutorial) usa il requester
del gioco (ReqFileRequester di req.library a $44F7CE, stub $2C0CCE) nella cartella chiesta; la finestra di
Windows resta solo come ripiego (l'asl vero vuole gadtools e BOOPSI della ROM). `-t` in questa versione apre
translator.library ma non la usa (il flag a ($642,A4) non e' mai letto): i giocatori si chiamano coi campioni.
Gli sprite di graphics (GetSprite/MoveSprite: il riquadro di selezione) si disegnano in os_video, 2x2 come il
puntatore; Undo e' un gadget immagine (AddGadget) a 611,31 che compare dopo una mossa.
Effetti e voci: il gioco lancia `JCsound`/`JCspeech` (in `TotalChaos/c`) con Execute; la shell li fa in C
(`shell_jcsound` in amiga_dos.c: 8SVX, file TEXTLINK, canali da audio.device con `os_audio_c_suona` in
amiga_device.c). Senza "run" il gioco aspetta la fine della voce e poi butta i messaggi arrivati intanto (anche
un MENUPICK): e' cosi' anche sull'Amiga. Argomenti predefiniti "-p -t" (DblPAL). Il gioco apre 10 schermi
(MAX_SCHERMI 16). Le stringhe dei cataloghi hanno argomenti posizionali (%1$s): `os_formatta` li capisce.
Le prove senza finestra non sono del tutto ripetibili (l'attesa dipende dal tempo vero): una scelta di menu
puo' cadere in un quadro diverso.
Codice caricato a runtime (Mod.ChaosTheme78: modulo col suo player in 68000): lo esegue Musashi
(amiga_interprete.c, GameSpec.dispatch_override); le chiamate al programma e alle librerie tornano native.
I JMP indicizzati non risolti (hybrid_jmp_interpret) sono chiamate in coda (recomp_tail_call): annidati
riempivano la pila del C (stack overflow dopo ~200000 quadri di attesa). m68k-recomp-core: switch SAS/C fino a
2048 voci. Suoni senza canali liberi aspettano (come ADCMD_ALLOCATE senza NOWAIT). Altre prove:
`tools/prova_menu.py` (ogni voce di menu), `tools/prova_moduli.py` (ogni modulo musicale via MusicCount.txt),
`tools/comandi_suoni.py` + AMIGA_COMANDI/AMIGA_SOLO_CARICA (ogni campione), `tools/prova_schermate.py` (ogni
ILBM). Partita di soli maghi del computer: ESC (letto al prossimo cambio di fase) chiede "Vuoi veramente
iniziare un nuovo gioco?", la ✓ in basso a destra (602,462) torna alle impostazioni, la ✗ continua. Stalli a
fine partita: 8 partite fino a 1,5 milioni di quadri con AMIGA_VERIFICA=2 finite tutte, 0 funzioni sbagliate
(i generatori circondati non evocano, da manuale). `--debug`: finestra di debug (F11) con carico, chiamate
ricompilate/di sistema/Musashi al secondo, copertura, chip custom, CIA, Paula, memoria, API piu' usate, ultimi
eventi; la copertura delle partite giocate si somma tra le sessioni in `build/cmake/copertura_giocatore.bin/.txt`
(ogni 30 s e all'uscita); `tools/copertura.py` la unisce alle prove in `build/copertura.md`. I punti di chiamata
totali li scrive la build (`copertura_siti.bin`, tools/siti_copertura.py). `AMIGA_DEBUG_FOTO=<quadro>`: la
finestra in debug_finestra.bmp anche senza finestra. Le prove (partita.ps1) usano `build/dati_prova`: il 14/10
lasciavano nei dati veri record di HighScores con l'ora finta (tolti; copia in HighScores.prima_della_pulizia).
Non c'e' editor nella 7.11 (vedi `..\..\Documenti\Opzioni_e_funzioni_nascoste.md`).

## Attenzione
Il 14/10 un agente OpenCode ha cancellato file da C:\ : cancella solo con `Remove-Item -LiteralPath` su un percorso
completo verificato. Bash non riesce a fare fork: usa PowerShell e `python -I`. Negli script PowerShell niente
nomi come `rd(`: `rd` e' l'alias di Remove-Item e il comando viene bloccato.
