// Mesure de la latence d'entree (variable d'environnement TGO_LATENCY_LOG=<fichier.csv>), cf. notes/input-latency.md.
// Sans la variable, rien n'est actif : chaque point de mesure se reduit au test de tgo::latency::g_enabled.
// Une ligne par evenement : <type>,<t en microsecondes>,<valeurs...>. Analyse : tools/latency/analyze_latency.py.
//   in   entree vue par l'hote (echantillonnage de update_gfx), joueur 1 : boutons, x*100, y*100
//   rd   lecture par le jeu (osContGetReadData), joueur 1 : boutons, x*100, y*100
//   dl   display list recue par le thread graphique : numero
//   wl   fin de son traitement par RT64 : numero, identifiant du workload RT64
//   vi   mise a jour d'ecran (VI) transmise a RT64 : adresse de l'image
//   cur  le jeu change la selection d'un menu (hook du curseur) : objet
//   cmv  premiere display list ou le curseur a bouge depuis : numero
//   scn  changement de scene du jeu (0 logos, 1 menus, 2 course)
//   pr   present() de RT64 : workload, image (interpolation), nombre d'images, numero de present DXGI
//   sync statistiques DXGI : numero du dernier present affiche, instant de l'affichage (us)
#pragma once

#include <cstdint>

namespace tgo::latency {

extern bool g_enabled;

void init();
int64_t now_us();
// Convertit un instant QueryPerformanceCounter (DXGI) dans la meme base de temps que now_us.
int64_t qpc_to_us(int64_t counter);
void event(const char* kind, int64_t a = 0, int64_t b = 0, int64_t c = 0, int64_t d = 0);
void event_at(const char* kind, int64_t t_us, int64_t a = 0, int64_t b = 0, int64_t c = 0, int64_t d = 0);
// Periode reelle de la boucle principale (update_gfx), resumee a la fermeture.
void main_loop_tick();
void finish();

} // namespace tgo::latency
