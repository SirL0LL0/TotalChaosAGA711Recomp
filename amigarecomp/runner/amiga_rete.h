/* amiga_rete.h - il gioco in rete: chi ospita esegue il gioco e manda agli
 * altri (spettatori) il video e l'audio; il giocatore che ha il controllo
 * manda mouse e tastiera. TCP, LAN o IP diretto (amiga_rete.c). */
#pragma once
#include <stdint.h>

#define RETE_PORTA 7790                      /* predefinita */
#define RETE_MAX_POSTI 8                     /* 0 = chi ospita, 1-7 i giocatori collegati */

/* chi ospita: apre la porta (0 = predefinita); 0 se non riesce */
int  rete_ospita(int porta, const char *nome);
int  rete_ospite_attivo(void);
/* a ogni quadro: nuovi collegati, ingressi ricevuti, video da mandare */
void rete_ospite_quadro(const uint32_t *px, int larghezza, int altezza);
/* l'audio appena prodotto (48 kHz, stereo, 16 bit) */
void rete_ospite_audio(const int16_t *campioni, int n);
/* il posto che comanda adesso (0 = chi ospita) */
int  rete_posto_al_comando(void);
void rete_dai_comando(int posto);
/* ingressi del posto al comando, se e' un giocatore collegato: 1 e mouse in
 * x, y, sinistro, destro; i tasti li passa da se' a os_intuition_tasto */
int  rete_ingressi_remoti(int *x, int *y, int *sinistro, int *destro);
/* il mago di turno (1-8, 0 = nessuno: impostazioni, menu), dal gioco
 * (tc_spec.c): il controllo passa da solo a chi ha quel mago */
extern int (*rete_mago_di_turno)(void);

/* nomi dei posti per la barra di stato: "" se il posto e' libero */
const char *rete_nome_posto(int posto);

/* chi si collega: apre la finestra, mostra il video dell'ospite, manda gli
 * ingressi; esce quando la finestra si chiude o il collegamento cade */
int  rete_unisciti(const char *indirizzo, const char *nome, int mago);   /* mago 0 = lo sceglie chi ospita */
