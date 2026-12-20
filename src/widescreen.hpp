// Ecran large : adaptation du jeu au format de la fenetre (hooks dans src/widescreen.cpp).
#pragma once

namespace tgo::widescreen {

// Largeur / hauteur de l'image affichee. 0 : desactive. Appelable depuis n'importe quel thread.
void set_aspect(float aspect);

} // namespace tgo::widescreen
