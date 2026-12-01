/* tc_spec.c - Total Chaos AGA 7.11 per il runner: cosa mettere in memoria,
 * quali librerie del gioco registrare, dove sono i dati, come partire.
 *
 * I dati sono l'hardfile estratto (tools/estrai_hdf.py): la cartella DH0 con
 * il Workbench minimo (Libs, Devs, Fonts, Locale...) e TotalChaos/. Come la
 * Startup-Sequence: assegnazioni di sistema, ENV: e T: in RAM:, poi
 * "CD SYS:TotalChaos" e "Chaos -t". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#include <SDL.h>

#include "game_spec.h"
#include "genesis_runtime.h"
#include "amiga_os.h"
#include "chaos_segmenti.h"

extern uint32_t os_fine_programma;

/* l'immagine del programma: caricata dai file installati (tc_immagine.c),
 * niente file preparati da distribuire */
int tc_costruisci_immagine(const char *cartella_gioco, uint8_t *mem, char *err, size_t ne);
static int carica_immagine(const char *dati) {
    char cart[1100], err[700];
    snprintf(cart, sizeof cart, "%s/TotalChaos", dati);
    if (tc_costruisci_immagine(cart, g_amiga_mem, err, sizeof err)) return 1;
    fprintf(stderr, "%s\n", err);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Total Chaos AGA", err, NULL);
    return 0;
}

/* la cartella DH0 (quella con TotalChaos/Chaos): TC_DATI, poi "dati" accanto
 * all'eseguibile, poi dati_gioco/DH0 del repository (build/cmake/..\..) */
static int ha_dati(const char *cartella) {
    char p[1100];
    snprintf(p, sizeof p, "%s/TotalChaos/Chaos", cartella);
    FILE *f = fopen(p, "rb");
    if (f) fclose(f);
    return f != NULL;
}

static const char *trova_dati(void) {
    static char p[1024];
    const char *e = getenv("TC_DATI");
    if (e && ha_dati(e)) return e;
    char *amiga_cartella_utente(void);
    char *qui = amiga_cartella_utente();
    snprintf(p, sizeof p, "%sinstall", qui ? qui : "");          /* installato dal launcher */
    if (!ha_dati(p)) snprintf(p, sizeof p, "%sdati", qui ? qui : "");
    if (!ha_dati(p)) snprintf(p, sizeof p, "%s..\\..\\dati_gioco\\DH0", qui ? qui : "");
    SDL_free(qui);
    return ha_dati(p) ? p : NULL;
}

void amiga_cpu_del_gioco(int x);

/* il mago di turno per il gioco in rete (amiga_rete.c): $325C(A4), la
 * parola lunga accanto alla casella selezionata ($3258), 1-8; trovata
 * confrontando la memoria dopo gli annunci "Player N" */
#include "amiga_rete.h"
static int tc_mago_di_turno(void) {
    uint32_t m = R32(0x4CC1C4);
    return m >= 1 && m <= 8 ? (int)m : 0;
}

/* Partita deterministica (AMIGA_DETERMINISTICO=1, per il gioco in rete in cui
 * ognuno esegue la sua copia nella sua lingua): la stessa partita, con gli
 * stessi ingressi, deve dare le stesse mosse su ogni copia, qualunque sia la
 * lingua e il tempo che passa. Fuori da questo modo il gioco resta com'e'.
 *
 * Il generatore di caso del gioco ($2B99AC, e $2B99C6 col limite in D1) ha lo
 * stato in $6F4(A4), che parte sempre dallo stesso valore: la varieta' delle
 * partite viene dalle estrazioni fatte da testi e suoni, che dipendono dal
 * tempo (le frasi "sta pensando", la descrizione della creatura sotto il
 * puntatore) e dalla lingua (le frasi parlate: elenchi diversi per lingua).
 * Nel modo deterministico quelle chiamate (riconosciute dal ritorno) usano uno
 * stato loro, e il caso della partita lo avanzano solo le mosse. */
#define TC_SEME 0x4C965Cu                      /* $6F4(A4) */
void func_2B99AC(void);
void func_2B99C6(void);
typedef void (*tc_fn_t)(void);
extern int (*g_recomp_call_hook)(tc_fn_t fn);
void recomp_call_func_direct(tc_fn_t fn);
static int (*s_aggancio_prima)(tc_fn_t fn);
static uint32_t s_seme_commenti = 0x2468ACE1u;
static FILE *s_log_caso;
static unsigned s_estrazioni, s_foto_caso;
extern uint64_t g_os_quadri;
/* i ritorni delle chiamate "cosmetiche"; altri per prova: AMIGA_CASO_COSMETICI=hex,hex */
static uint32_t s_cosmetici[48] = {
    0x268FBCu, 0x2691BEu, 0x269356u, 0x269456u,    /* frasi parlate (MiscellaneousSpeech) */
    0x24EC18u, 0x268272u,                          /* frasi di TalkListsDir */
    0x24D688u,                                     /* "<mago> sta pensando..." */
    0x2570BCu, 0x25717Eu, 0x2573A2u, 0x25740Cu,    /* descrizione della creatura (riga di stato) */
    0x257510u, 0x257562u,
    0x259D74u, 0x259DAEu, 0x259E0Au,               /* quale campione per un effetto (JCsound) */
};
static int s_n_cosmetici = 16, s_deterministico;
static int cosmetico(uint32_t r) {
    for (int i = 0; i < s_n_cosmetici; i++) if (s_cosmetici[i] == r) return 1;
    return 0;
}
/* La linea di vista ($2B8EB0, $2B832A) prova i pixel di una maschera a 1 bit
 * ($2CEFBE, e $2CEFBA) con le sagome delle creature. Il task che anima le
 * caselle ($26089A dal ciclo a $2612E0) ridisegna le sagome anche li', col
 * fotogramma del momento: la linea di vista dipendeva dal tempo, e due copie
 * della partita (lingue diverse, computer diversi) si separavano. Qui il task
 * delle animazioni disegna le maschere in un buffer di scarto: nelle maschere
 * restano le sagome disegnate dalla partita. Le tabelle $40504C e $405404 hanno
 * per ogni casella (17 x 14) il suo angolo nella maschera. */
#define TC_CASELLE 238
void func_26089A(void);
static uint32_t s_scarto;                          /* 2 maschere da $A000 */
static int s_maschere_ferme;
static void tc_maschere_altrove(uint32_t salva[2][TC_CASELLE]) {
    static const uint32_t tab[2] = { 0x40504Cu, 0x405404u }, base[2] = { 0x2CEFBEu, 0x2CEFBAu };
    for (int m = 0; m < 2; m++) {
        uint32_t b = R32(base[m]);
        for (int k = 0; k < TC_CASELLE; k++) {
            uint32_t e = R32(tab[m] + 4u * k);
            salva[m][k] = e;
            if (b && e - b < 0xA000u) W32(tab[m] + 4u * k, s_scarto + 0xA000u * m + (e - b));
        }
    }
}
static void tc_maschere_rimetti(uint32_t salva[2][TC_CASELLE]) {
    static const uint32_t tab[2] = { 0x40504Cu, 0x405404u };
    for (int m = 0; m < 2; m++)
        for (int k = 0; k < TC_CASELLE; k++) W32(tab[m] + 4u * k, salva[m][k]);
}

static unsigned s_traccia_da, s_traccia_a;
static uint32_t s_task_gioco;                      /* il processo di Chaos: la prima chiamata */
static int tc_aggancio(tc_fn_t fn) {
    if (!s_task_gioco) s_task_gioco = R32(R32(4) + 276);
    if (fn == func_26089A && s_maschere_ferme && R32(R32(4) + 276) != s_task_gioco) {
        uint32_t salva[2][TC_CASELLE];
        tc_maschere_altrove(salva);
        recomp_call_func_direct(fn);
        tc_maschere_rimetti(salva);
        return 1;
    }
    if (s_log_caso && s_estrazioni >= s_traccia_da && s_estrazioni < s_traccia_a)  /* AMIGA_TRACCIA_CASO=da-a */
        fprintf(s_log_caso, "  c %06X T%X\n", R32(g_cpu.A[7]), R32(R32(4) + 276));
    if (fn == func_2B99AC || fn == func_2B99C6) {
        if (s_deterministico && cosmetico(R32(g_cpu.A[7]))) {
            uint32_t seme = R32(TC_SEME);
            W32(TC_SEME, s_seme_commenti);
            recomp_call_func_direct(fn);
            s_seme_commenti = R32(TC_SEME);
            W32(TC_SEME, seme);
            return 1;
        }
        {
            if (s_log_caso) {                      /* AMIGA_LOG_CASO: le estrazioni della partita */
                uint32_t ritorno = R32(g_cpu.A[7]);
                recomp_call_func_direct(fn);
                fprintf(s_log_caso, "%u %06X %08X q%llu T%X\n", ++s_estrazioni, ritorno, R32(TC_SEME),
                        (unsigned long long)g_os_quadri, R32(R32(4) + 276));   /* ThisTask */
                if (s_estrazioni == s_foto_caso) {     /* AMIGA_FOTO_CASO=n: la memoria del programma */
                    char nome[1100];
                    snprintf(nome, sizeof nome, "%s.mem", getenv("AMIGA_LOG_CASO"));
                    FILE *m = fopen(nome, "wb");
                    if (m) {                       /* chip e programma, poi 8 MB di fast */
                        fwrite(g_amiga_mem, 1, 0x500000, m);
                        fwrite(g_amiga_mem + 0x08000000u, 1, 0x800000, m);
                        fclose(m);
                    }
                }
                return 1;
            }
        }
    }
    return s_aggancio_prima ? s_aggancio_prima(fn) : 0;
}

static void tc_avvia(void) {
    rete_mago_di_turno = tc_mago_di_turno;
    if (getenv("AMIGA_LOG_CASO")) s_log_caso = fopen(getenv("AMIGA_LOG_CASO"), "w");
    if (getenv("AMIGA_FOTO_CASO")) s_foto_caso = (unsigned)atoi(getenv("AMIGA_FOTO_CASO"));
    if (getenv("AMIGA_TRACCIA_CASO")) sscanf(getenv("AMIGA_TRACCIA_CASO"), "%u-%u", &s_traccia_da, &s_traccia_a);
    for (const char *c = getenv("AMIGA_CASO_COSMETICI"); c && *c && s_n_cosmetici < 48;) {
        char *f;
        s_cosmetici[s_n_cosmetici++] = (uint32_t)strtoul(c, &f, 16);
        c = *f ? f + 1 : f;
    }
    s_deterministico = getenv("AMIGA_DETERMINISTICO") != NULL;
    if (s_deterministico || s_log_caso) {
        s_aggancio_prima = g_recomp_call_hook;
        g_recomp_call_hook = tc_aggancio;
    }
    amiga_cpu_del_gioco(40);                       /* 68060 a 50 MHz, come consiglia il gioco */
    os_inizio_chip = CHAOS_FINE_CHIP;              /* i hunk CHIP del gioco stanno sotto */
    os_fine_programma = CHAOS_FINE;
    const char *dati = trova_dati();
    if (!dati) {
        const char *m = "Non trovo i dati di Total Chaos (DH0 con TotalChaos/Chaos).\n"
                        "Estrai l'hardfile con tools/estrai_hdf.py e metti DH0 nella cartella \"dati\" "
                        "accanto al programma, o indica la cartella con la variabile TC_DATI.";
        fprintf(stderr, "%s\n", m);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Total Chaos AGA", m, NULL);
        exit(1);
    }
    if (!carica_immagine(dati)) exit(1);
    static char sub[1100], ram[1100];
#define CARTELLA(nome) (snprintf(sub, sizeof sub, "%s/%s", dati, nome), sub)
    /* RAM: per ENV: e T: (il gioco ci scrive), accanto all'eseguibile */
    char *amiga_cartella_utente(void);
    char *qui = amiga_cartella_utente();
    snprintf(ram, sizeof ram, "%sRAM", qui ? qui : "");
    SDL_free(qui);
    if (getenv("TC_RAM")) snprintf(ram, sizeof ram, "%s", getenv("TC_RAM"));   /* prove in parallelo */
    _mkdir(ram);
    os_init();
    if (s_deterministico) {                        /* vedi tc_maschere_altrove */
        s_scarto = os_alloca(2 * 0xA000u, 0);
        s_maschere_ferme = s_scarto != 0;
    }
    os_dos_init(dati);
    os_grafica_init();
    os_intuition_init();
    os_device_init();
    os_utility_init();
    os_keymap_init();
    os_layers_init();
    os_asl_init();
    os_iffparse_init();                            /* il Workbench che il gioco apre, in C */
    os_diskfont_init();
    for (size_t i = 0; i < sizeof chaos_librerie / sizeof chaos_librerie[0]; i++)
        os_libreria_disco(chaos_librerie[i].nome, chaos_librerie[i].seglist, chaos_librerie[i].dati,
                          chaos_librerie[i].vettori, chaos_librerie[i].struttura, chaos_librerie[i].init);
    extern void os_req_aggancia(void);
    os_req_aggancia();                             /* Salva senza finestra (amiga_asl.c) */
    extern void tc_testi_fissi_avvia(const char *dati);
    tc_testi_fissi_avvia(dati);                    /* le frasi inglesi del programma nella lingua scelta */
    /* nei tutorial il mago del giocatore ha il nome del giocatore 1 */
    extern void tc_tutorial_imposta(const char *dati);
    extern void tc_tutorial_estratto(const char *archivio, const char *cartella);
    extern void (*os_lha_estratto)(const char *archivio, const char *cartella_host);
    tc_tutorial_imposta(dati);
    os_lha_estratto = tc_tutorial_estratto;
    /* i moduli PowerPacker (Pandora's Box) decompressi una volta sul disco */
    extern void tc_pp20_cartella(const char *cartella);
    tc_pp20_cartella(CARTELLA("TotalChaos/Sounds/MovementMods"));
    os_dos_volume("TotalChaos");
    os_dos_assegna("TotalChaos", dati);
    os_dos_assegna("DH0", dati);
    os_dos_assegna("SYS", dati);
    os_dos_assegna("C", CARTELLA("C"));
    os_dos_assegna("S", CARTELLA("S"));
    os_dos_assegna("L", CARTELLA("L"));
    os_dos_assegna("LIBS", CARTELLA("Libs"));
    os_dos_assegna("DEVS", CARTELLA("Devs"));
    os_dos_assegna("FONTS", CARTELLA("Fonts"));
    os_dos_assegna("LOCALE", CARTELLA("Locale"));
    os_dos_assegna("PROGDIR", CARTELLA("TotalChaos"));      /* la cartella di Chaos */
    os_dos_assegna("RAM", ram);
    os_dos_assegna("ENV", ram);
    os_dos_assegna("T", ram);
    /* "-p -t", la riga della Startup-Sequence quando VideoSel sceglie il
     * DblPAL: schermi DblPAL 640x512 senza interlacciamento (-p) e il
     * narrator che dice anche i nomi (-t). TC_ARGOMENTI per cambiarli */
    os_prepara_avvio(CHAOS_CARICA >> 2, getenv("TC_ARGOMENTI") ? getenv("TC_ARGOMENTI") : "-p -t", "Chaos");
    os_dos_processo();
    os_dos_cd(CARTELLA("TotalChaos"));
#undef CARTELLA
    os_chiama_68k(CHAOS_INGRESSO);
}

/* la finestra di debug (F11 con --debug): per ora nessuna variabile del gioco */
#include "amiga_debug.h"
const debug_gioco_t g_debug_gioco = { 0 };

/* il codice caricato a runtime (Mod.ChaosTheme78, un modulo col suo player
 * in 68000) lo esegue Musashi: amiga_interprete.c */
int amiga_interpreta(uint32_t addr);

/* --installa <TotalChaosAGAr6.lha>: installa il gioco in TC_DATI o "dati"
 * accanto al programma, con le modifiche di tc_modifiche.bin accanto al
 * programma; --installa-originale: senza modifiche (per tools/crea_modifiche.py) */
#include "tc_installa.h"
static void mostra(void *ctx, int fatti, int totale, const char *fase) {
    (void)ctx;
    fprintf(stderr, "\r%s: %d/%d   ", fase, fatti, totale);
}
static int tc_argomento(const char *k, const char *v) {
    int originale = !strcmp(k, "--installa-originale");
    if ((strcmp(k, "--installa") && !originale) || !v) return 0;
    char *qui = SDL_GetBasePath();
    char dati[1100], mod[1100], m[800];
    snprintf(dati, sizeof dati, "%s", getenv("TC_DATI") ? getenv("TC_DATI") : "");
    char *amiga_cartella_utente(void);
    char *u = amiga_cartella_utente();
    if (!dati[0]) snprintf(dati, sizeof dati, "%sinstall", u ? u : "");
    SDL_free(u);
    snprintf(mod, sizeof mod, "%stc_modifiche.bin", qui ? qui : "");
    SDL_free(qui);
    int ok = tc_installa(v, dati, originale ? NULL : mod, mostra, NULL, m, sizeof m);
    void tc_segna_installato(const char *install);                  /* tc_launcher.c */
    if (ok && !originale) tc_segna_installato(dati);
    fprintf(stderr, "\n%s\n", m);
    exit(ok ? 0 : 1);
}

const GameSpec g_game_spec = {
    .display_name = "Total Chaos AGA 7.11",
    .short_name = "TotalChaos",
    .call_entry_point = tc_avvia,
    .dispatch_override = amiga_interpreta,
    .handle_arg = tc_argomento,
};
