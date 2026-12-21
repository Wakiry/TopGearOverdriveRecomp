// Langues du launcher : changement immediat (aucun redemarrage), choix enregistre dans graphics.json ("language").
#pragma once

#include <initializer_list>
#include <string>

namespace tgo::launcher::i18n {

enum class Lang : int { Fr, En, De, Es, It, PtBr, Nl, Pl, Ru, Count };

const char* code(Lang l);                // "fr", "en"... (graphics.json)
const char* native_name(Lang l);         // nom dans la langue elle-meme (UTF-8)
Lang system_language();                  // langue de Windows si elle est disponible, sinon anglais
Lang from_code(const std::string& code); // vide ou inconnu : system_language()
void set_language(Lang l);
Lang language();

// Texte traduit ; la cle est le texte francais.
const char* tr(const char* fr);
// Traduction si le texte est dans la table, sinon le texte tel quel, sans message ("30", "x2"...).
const char* tr_or_same(const char* text);
// tr() avec remplacement de {0}, {1}...
std::string trf(const char* fr, std::initializer_list<std::string> args);

} // namespace tgo::launcher::i18n
