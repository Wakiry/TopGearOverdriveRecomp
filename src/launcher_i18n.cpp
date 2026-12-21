// Traductions du launcher. Cle : le texte francais ; colonnes dans l'ordre de Lang (fr, en, de, es, it, pt-BR, nl, pl, ru).
// Un texte absent de la table s'affiche en francais (un message le signale une fois dans la console).
#include "launcher_i18n.hpp"

#include <array>
#include <cstdio>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#if defined(_WIN32)
#   ifndef NOMINMAX
#       define NOMINMAX
#   endif
#   include <windows.h>
#endif

namespace tgo::launcher::i18n {

namespace {

constexpr int kLangs = static_cast<int>(Lang::Count);
using Row = std::array<const char8_t*, kLangs>;

const Row kRows[] = {
    { u8"Reconnue :", u8"Recognized:", u8"Erkannt:", u8"Reconocida:", u8"Riconosciuta:", u8"Reconhecida:", u8"Herkend:", u8"Rozpoznano:", u8"Распознан:" },
    { u8"Introuvable : choisis le fichier de ta ROM (.z64, .n64 ou .v64).", u8"Not found: choose your ROM file (.z64, .n64 or .v64).", u8"Nicht gefunden: Wähle deine ROM-Datei (.z64, .n64 oder .v64).", u8"No encontrada: elige el archivo de tu ROM (.z64, .n64 o .v64).", u8"Non trovata: scegli il file della tua ROM (.z64, .n64 o .v64).", u8"Não encontrada: escolha o arquivo da sua ROM (.z64, .n64 ou .v64).", u8"Niet gevonden: kies je ROM-bestand (.z64, .n64 of .v64).", u8"Nie znaleziono: wybierz plik ROM (.z64, .n64 lub .v64).", u8"Не найден: выберите файл ROM (.z64, .n64 или .v64)." },
    { u8"Choisir la ROM...", u8"Choose ROM...", u8"ROM auswählen...", u8"Elegir ROM...", u8"Scegli ROM...", u8"Escolher ROM...", u8"ROM kiezen...", u8"Wybierz ROM...", u8"Выбрать ROM..." },
    { u8"ROM Nintendo 64", u8"Nintendo 64 ROM", u8"Nintendo-64-ROM", u8"ROM de Nintendo 64", u8"ROM Nintendo 64", u8"ROM de Nintendo 64", u8"Nintendo 64-ROM", u8"ROM Nintendo 64", u8"ROM Nintendo 64" },
    { u8"Ce fichier n'est pas la ROM attendue ({0}).", u8"This file is not the expected ROM ({0}).", u8"Diese Datei ist nicht die erwartete ROM ({0}).", u8"Este archivo no es la ROM esperada ({0}).", u8"Questo file non è la ROM prevista ({0}).", u8"Este arquivo não é a ROM esperada ({0}).", u8"Dit bestand is niet de verwachte ROM ({0}).", u8"Ten plik nie jest oczekiwanym ROM-em ({0}).", u8"Этот файл не является нужным ROM ({0})." },
    { u8"Affichage", u8"Display", u8"Anzeige", u8"Pantalla", u8"Schermo", u8"Tela", u8"Weergave", u8"Ekran", u8"Экран" },
    { u8"Mode", u8"Mode", u8"Modus", u8"Modo", u8"Modalità", u8"Modo", u8"Modus", u8"Tryb", u8"Режим" },
    { u8"Fenêtre", u8"Window", u8"Fenster", u8"Ventana", u8"Finestra", u8"Janela", u8"Venster", u8"Okno", u8"Окно" },
    { u8"Plein écran", u8"Fullscreen", u8"Vollbild", u8"Pantalla completa", u8"Schermo intero", u8"Tela cheia", u8"Volledig scherm", u8"Pełny ekran", u8"Полный экран" },
    { u8"F11 bascule en cours de partie.", u8"F11 toggles it while playing.", u8"F11 wechselt während des Spiels.", u8"F11 cambia durante la partida.", u8"F11 cambia durante il gioco.", u8"F11 alterna durante o jogo.", u8"F11 schakelt om tijdens het spelen.", u8"F11 przełącza w trakcie gry.", u8"F11 переключает во время игры." },
    { u8"Format", u8"Aspect ratio", u8"Seitenverhältnis", u8"Formato", u8"Formato", u8"Proporção", u8"Beeldverhouding", u8"Proporcje", u8"Формат" },
    { u8"4:3 d'origine", u8"Original 4:3", u8"Original 4:3", u8"4:3 original", u8"4:3 originale", u8"4:3 original", u8"Origineel 4:3", u8"Oryginalne 4:3", u8"Исходный 4:3" },
    { u8"Écran large", u8"Widescreen", u8"Breitbild", u8"Panorámica", u8"Panoramico", u8"Widescreen", u8"Breedbeeld", u8"Panoramiczny", u8"Широкий экран" },
    { u8"Écran large : la course s'élargit au format de la fenêtre (1 et 2 joueurs). Les menus et les courses à 3-4 joueurs restent en 4:3.", u8"Widescreen: races widen to the window's shape (1 and 2 players). Menus and 3-4 player races stay 4:3.", u8"Breitbild: Rennen werden auf das Fensterformat verbreitert (1 und 2 Spieler). Menüs und Rennen mit 3-4 Spielern bleiben 4:3.", u8"Panorámica: las carreras se ensanchan al formato de la ventana (1 y 2 jugadores). Los menús y las carreras de 3-4 jugadores siguen en 4:3.", u8"Panoramico: le gare si allargano al formato della finestra (1 e 2 giocatori). Menu e gare a 3-4 giocatori restano in 4:3.", u8"Widescreen: as corridas se alargam ao formato da janela (1 e 2 jogadores). Menus e corridas de 3-4 jogadores continuam em 4:3.", u8"Breedbeeld: races worden verbreed naar de vorm van het venster (1 en 2 spelers). Menu's en races met 3-4 spelers blijven 4:3.", u8"Panoramiczny: wyścigi rozszerzają się do proporcji okna (1 i 2 graczy). Menu i wyścigi 3-4 graczy pozostają w 4:3.", u8"Широкий экран: гонки растягиваются под формат окна (1 и 2 игрока). Меню и гонки на 3-4 игрока остаются 4:3." },
    { u8"Latence", u8"Latency", u8"Latenz", u8"Latencia", u8"Latenza", u8"Latência", u8"Latentie", u8"Opóźnienie", u8"Задержка" },
    { u8"Normale", u8"Normal", u8"Normal", u8"Normal", u8"Normale", u8"Normal", u8"Normaal", u8"Normalne", u8"Обычная" },
    { u8"Réduite (conseillé)", u8"Reduced (recommended)", u8"Reduziert (empfohlen)", u8"Reducida (recomendado)", u8"Ridotta (consigliato)", u8"Reduzida (recomendado)", u8"Verlaagd (aanbevolen)", u8"Zmniejszone (zalecane)", u8"Сниженная (рекомендуется)" },
    { u8"Minimale", u8"Minimal", u8"Minimal", u8"Mínima", u8"Minima", u8"Mínima", u8"Minimaal", u8"Minimalne", u8"Минимальная" },
    { u8"Délai entre un appui et l'image. Réduite : l'image s'affiche dès qu'elle est prête (environ 15 ms de moins). Minimale : encore 10 à 15 ms de moins avec des images par seconde au-delà de l'originale, mouvement un peu moins régulier.", u8"Delay between a button press and the picture. Reduced: each frame is shown as soon as it is ready (about 15 ms less). Minimal: another 10 to 15 ms less when frames per second are above the original, with slightly less even motion.", u8"Verzögerung zwischen Tastendruck und Bild. Reduziert: Jedes Bild wird angezeigt, sobald es fertig ist (etwa 15 ms weniger). Minimal: weitere 10 bis 15 ms weniger, wenn die Bilder pro Sekunde über dem Original liegen, mit etwas weniger gleichmäßiger Bewegung.", u8"Retraso entre una pulsación y la imagen. Reducida: cada imagen se muestra en cuanto está lista (unos 15 ms menos). Mínima: otros 10 a 15 ms menos cuando las imágenes por segundo superan las originales, con un movimiento algo menos regular.", u8"Ritardo tra la pressione di un tasto e l'immagine. Ridotta: ogni immagine appare appena è pronta (circa 15 ms in meno). Minima: altri 10-15 ms in meno quando i fotogrammi al secondo superano gli originali, con un movimento un po' meno regolare.", u8"Atraso entre um toque e a imagem. Reduzida: cada imagem aparece assim que fica pronta (cerca de 15 ms a menos). Mínima: mais 10 a 15 ms a menos quando os quadros por segundo passam do original, com movimento um pouco menos regular.", u8"Vertraging tussen een druk op een knop en het beeld. Verlaagd: elk beeld verschijnt zodra het klaar is (ongeveer 15 ms minder). Minimaal: nog eens 10 tot 15 ms minder als de beelden per seconde hoger zijn dan het origineel, met iets minder gelijkmatige beweging.", u8"Opóźnienie między naciśnięciem przycisku a obrazem. Zmniejszone: każda klatka pojawia się, gdy tylko jest gotowa (około 15 ms mniej). Minimalne: kolejne 10–15 ms mniej, gdy klatek na sekundę jest więcej niż w oryginale, przy nieco mniej równym ruchu.", u8"Задержка между нажатием и изображением. Сниженная: каждый кадр выводится сразу, как только готов (примерно на 15 мс меньше). Минимальная: ещё на 10–15 мс меньше при частоте кадров выше исходной, движение чуть менее равномерное." },
    { u8"Originale (25 en course)", u8"Original (25 in races)", u8"Original (25 im Rennen)", u8"Original (25 en carrera)", u8"Originale (25 in gara)", u8"Original (25 na corrida)", u8"Origineel (25 in races)", u8"Oryginalna (25 w wyścigu)", u8"Исходная (25 в гонке)" },
    { u8"Celle de l'écran", u8"Match display", u8"Wie Bildschirm", u8"La de la pantalla", u8"Quella dello schermo", u8"A da tela", u8"Gelijk aan scherm", u8"Jak ekran", u8"Как у экрана" },
    { u8"Images par seconde", u8"Frames per second", u8"Bilder pro Sekunde", u8"Imágenes por segundo", u8"Fotogrammi al secondo", u8"Quadros por segundo", u8"Beelden per seconde", u8"Klatki na sekundę", u8"Кадров в секунду" },
    { u8"Images intermédiaires calculées entre celles du jeu : plus fluide, vitesse du jeu inchangée. Limité à la fréquence de l'écran.", u8"Extra frames computed between the game's own: smoother, game speed unchanged. Limited to the display's refresh rate.", u8"Zwischenbilder werden zwischen den Bildern des Spiels berechnet: flüssiger, Spieltempo unverändert. Begrenzt auf die Bildwiederholrate des Bildschirms.", u8"Imágenes intermedias calculadas entre las del juego: más fluido, misma velocidad de juego. Limitado a la frecuencia de la pantalla.", u8"Fotogrammi intermedi calcolati tra quelli del gioco: più fluido, velocità di gioco invariata. Limitato alla frequenza dello schermo.", u8"Quadros intermediários calculados entre os do jogo: mais fluido, velocidade do jogo inalterada. Limitado à frequência da tela.", u8"Tussenbeelden berekend tussen die van het spel: vloeiender, spelsnelheid ongewijzigd. Beperkt tot de verversingssnelheid van het scherm.", u8"Klatki pośrednie obliczane między klatkami gry: płynniej, prędkość gry bez zmian. Ograniczone do częstotliwości ekranu.", u8"Промежуточные кадры между кадрами игры: плавнее, скорость игры не меняется. Ограничено частотой экрана." },
    { u8"Qualité de l'image", u8"Image quality", u8"Bildqualität", u8"Calidad de imagen", u8"Qualità dell'immagine", u8"Qualidade da imagem", u8"Beeldkwaliteit", u8"Jakość obrazu", u8"Качество изображения" },
    { u8"Résolution", u8"Resolution", u8"Auflösung", u8"Resolución", u8"Risoluzione", u8"Resolução", u8"Resolutie", u8"Rozdzielczość", u8"Разрешение" },
    { u8"Auto (suit la fenêtre)", u8"Auto (follows the window)", u8"Auto (folgt dem Fenster)", u8"Auto (según la ventana)", u8"Auto (segue la finestra)", u8"Auto (segue a janela)", u8"Auto (volgt het venster)", u8"Auto (według okna)", u8"Авто (по окну)" },
    { u8"Originale (320x240)", u8"Original (320x240)", u8"Original (320x240)", u8"Original (320x240)", u8"Originale (320x240)", u8"Original (320x240)", u8"Origineel (320x240)", u8"Oryginalna (320x240)", u8"Исходное (320x240)" },
    { u8"Auto : le plus grand multiple de 320x240 qui tient dans la fenêtre (x9 en 4K). Une valeur fixe ne change pas avec la taille de la fenêtre et soulage la carte graphique en plein écran.", u8"Auto: the largest multiple of 320x240 that fits the window (x9 in 4K). A fixed value does not change with the window size and eases the load on the graphics card in fullscreen.", u8"Auto: das größte Vielfache von 320x240, das ins Fenster passt (x9 in 4K). Ein fester Wert ändert sich nicht mit der Fenstergröße und entlastet die Grafikkarte im Vollbild.", u8"Auto: el mayor múltiplo de 320x240 que cabe en la ventana (x9 en 4K). Un valor fijo no cambia con el tamaño de la ventana y alivia la tarjeta gráfica en pantalla completa.", u8"Auto: il più grande multiplo di 320x240 che entra nella finestra (x9 in 4K). Un valore fisso non cambia con la dimensione della finestra e alleggerisce la scheda grafica a schermo intero.", u8"Auto: o maior múltiplo de 320x240 que cabe na janela (x9 em 4K). Um valor fixo não muda com o tamanho da janela e alivia a placa de vídeo em tela cheia.", u8"Auto: het grootste veelvoud van 320x240 dat in het venster past (x9 in 4K). Een vaste waarde verandert niet met de venstergrootte en ontlast de videokaart op volledig scherm.", u8"Auto: największa wielokrotność 320x240 mieszcząca się w oknie (x9 w 4K). Stała wartość nie zmienia się z rozmiarem okna i odciąża kartę graficzną na pełnym ekranie.", u8"Авто: наибольшее кратное 320x240, которое помещается в окно (x9 в 4K). Фиксированное значение не зависит от размера окна и снижает нагрузку на видеокарту в полноэкранном режиме." },
    { u8"Suréchantillonnage", u8"Supersampling", u8"Supersampling", u8"Supermuestreo", u8"Supersampling", u8"Supersampling", u8"Supersampling", u8"Supersampling", u8"Суперсэмплинг" },
    { u8"Non (conseillé)", u8"Off (recommended)", u8"Aus (empfohlen)", u8"No (recomendado)", u8"No (consigliato)", u8"Não (recomendado)", u8"Uit (aanbevolen)", u8"Wył. (zalecane)", u8"Выкл. (рекомендуется)" },
    { u8"x2 (4 fois plus de pixels)", u8"x2 (4 times more pixels)", u8"x2 (4-mal mehr Pixel)", u8"x2 (4 veces más píxeles)", u8"x2 (4 volte più pixel)", u8"x2 (4 vezes mais pixels)", u8"x2 (4 keer meer pixels)", u8"x2 (4 razy więcej pikseli)", u8"x2 (в 4 раза больше пикселей)" },
    { u8"x4 (16 fois plus, très lourd)", u8"x4 (16 times more, very heavy)", u8"x4 (16-mal mehr, sehr aufwendig)", u8"x4 (16 veces más, muy pesado)", u8"x4 (16 volte di più, molto pesante)", u8"x4 (16 vezes mais, muito pesado)", u8"x4 (16 keer meer, erg zwaar)", u8"x4 (16 razy więcej, bardzo ciężkie)", u8"x4 (в 16 раз больше, очень тяжело)" },
    { u8"Calcule l'image plus grande puis la réduit : bords un peu plus lisses, mais beaucoup plus de travail pour la carte graphique (saccades si elle ne suit pas). Le MSAA suffit en général. Limité automatiquement à 3840x2880.", u8"Renders a larger image then scales it down: slightly smoother edges, but far more work for the graphics card (stutter if it cannot keep up). MSAA is usually enough. Automatically limited to 3840x2880.", u8"Berechnet ein größeres Bild und verkleinert es: etwas glattere Kanten, aber viel mehr Arbeit für die Grafikkarte (Ruckeln, wenn sie nicht mithält). MSAA reicht meist aus. Automatisch auf 3840x2880 begrenzt.", u8"Calcula una imagen más grande y luego la reduce: bordes algo más suaves, pero mucho más trabajo para la tarjeta gráfica (tirones si no da abasto). El MSAA suele bastar. Limitado automáticamente a 3840x2880.", u8"Calcola un'immagine più grande e poi la riduce: bordi un po' più lisci, ma molto più lavoro per la scheda grafica (scatti se non regge). Di solito basta l'MSAA. Limitato automaticamente a 3840x2880.", u8"Calcula uma imagem maior e depois a reduz: bordas um pouco mais suaves, mas muito mais trabalho para a placa de vídeo (travadas se ela não acompanhar). O MSAA geralmente basta. Limitado automaticamente a 3840x2880.", u8"Berekent een groter beeld en verkleint het daarna: iets gladdere randen, maar veel meer werk voor de videokaart (haperingen als die het niet bijhoudt). MSAA is meestal genoeg. Automatisch beperkt tot 3840x2880.", u8"Oblicza większy obraz, a potem go zmniejsza: nieco gładsze krawędzie, ale dużo więcej pracy dla karty graficznej (przycięcia, jeśli nie nadąża). Zwykle wystarcza MSAA. Automatycznie ograniczone do 3840x2880.", u8"Рисует изображение большего размера и уменьшает его: края чуть глаже, но нагрузка на видеокарту намного выше (рывки, если она не справляется). Обычно достаточно MSAA. Автоматически ограничено 3840x2880." },
    { u8"Anticrénelage (MSAA)", u8"Anti-aliasing (MSAA)", u8"Kantenglättung (MSAA)", u8"Antialiasing (MSAA)", u8"Antialiasing (MSAA)", u8"Antisserrilhamento (MSAA)", u8"Anti-aliasing (MSAA)", u8"Antyaliasing (MSAA)", u8"Сглаживание (MSAA)" },
    { u8"Non", u8"Off", u8"Aus", u8"No", u8"No", u8"Não", u8"Uit", u8"Wył.", u8"Выкл." },
    { u8"Lisse les bords des objets.", u8"Smooths the edges of objects.", u8"Glättet die Kanten von Objekten.", u8"Suaviza los bordes de los objetos.", u8"Leviga i bordi degli oggetti.", u8"Suaviza as bordas dos objetos.", u8"Maakt de randen van objecten glad.", u8"Wygładza krawędzie obiektów.", u8"Сглаживает края объектов." },
    { u8"Netteté des textures", u8"Texture sharpness", u8"Texturschärfe", u8"Nitidez de texturas", u8"Nitidezza delle texture", u8"Nitidez das texturas", u8"Textuurscherpte", u8"Ostrość tekstur", u8"Чёткость текстур" },
    { u8"D'origine", u8"Original", u8"Original", u8"Original", u8"Originale", u8"Original", u8"Origineel", u8"Oryginalne", u8"Исходные" },
    { u8"Maximale", u8"Maximum", u8"Maximal", u8"Máxima", u8"Massima", u8"Máxima", u8"Maximaal", u8"Maksymalna", u8"Максимальная" },
    { u8"Maximale : textures lointaines plus nettes, adaptées à la haute résolution.", u8"Maximum: sharper distant textures, suited to high resolutions.", u8"Maximal: schärfere Texturen in der Ferne, passend für hohe Auflösungen.", u8"Máxima: texturas lejanas más nítidas, adecuadas para alta resolución.", u8"Massima: texture lontane più nitide, adatte all'alta risoluzione.", u8"Máxima: texturas distantes mais nítidas, adequadas para alta resolução.", u8"Maximaal: scherpere texturen in de verte, geschikt voor hoge resoluties.", u8"Maksymalna: ostrzejsze odległe tekstury, dobre przy wysokiej rozdzielczości.", u8"Максимальная: более чёткие дальние текстуры для высокого разрешения." },
    { u8"Textures", u8"Textures", u8"Texturen", u8"Texturas", u8"Texture", u8"Texturas", u8"Texturen", u8"Tekstury", u8"Текстуры" },
    { u8"Pack HD (userdata/textures)", u8"HD pack (userdata/textures)", u8"HD-Paket (userdata/textures)", u8"Pack HD (userdata/textures)", u8"Pacchetto HD (userdata/textures)", u8"Pacote HD (userdata/textures)", u8"HD-pakket (userdata/textures)", u8"Pakiet HD (userdata/textures)", u8"HD-пакет (userdata/textures)" },
    { u8"Autre pack...", u8"Other pack...", u8"Anderes Paket...", u8"Otro pack...", u8"Altro pacchetto...", u8"Outro pacote...", u8"Ander pakket...", u8"Inny pakiet...", u8"Другой пакет..." },
    { u8"Pack HD : textures refaites, chargées depuis userdata/textures/ (ou userdata/textures.rtz).", u8"HD pack: remade textures, loaded from userdata/textures/ (or userdata/textures.rtz).", u8"HD-Paket: neu erstellte Texturen, geladen aus userdata/textures/ (oder userdata/textures.rtz).", u8"Pack HD: texturas rehechas, cargadas desde userdata/textures/ (o userdata/textures.rtz).", u8"Pacchetto HD: texture rifatte, caricate da userdata/textures/ (o userdata/textures.rtz).", u8"Pacote HD: texturas refeitas, carregadas de userdata/textures/ (ou userdata/textures.rtz).", u8"HD-pakket: opnieuw gemaakte texturen, geladen uit userdata/textures/ (of userdata/textures.rtz).", u8"Pakiet HD: odnowione tekstury wczytywane z userdata/textures/ (lub userdata/textures.rtz).", u8"HD-пакет: переделанные текстуры из userdata/textures/ (или userdata/textures.rtz)." },
    { u8"Pack trouvé.", u8"Pack found.", u8"Paket gefunden.", u8"Pack encontrado.", u8"Pacchetto trovato.", u8"Pacote encontrado.", u8"Pakket gevonden.", u8"Znaleziono pakiet.", u8"Пакет найден." },
    { u8"Aucun pack dans userdata/textures/ : textures d'origine.", u8"No pack in userdata/textures/: original textures.", u8"Kein Paket in userdata/textures/: Originaltexturen.", u8"Ningún pack en userdata/textures/: texturas originales.", u8"Nessun pacchetto in userdata/textures/: texture originali.", u8"Nenhum pacote em userdata/textures/: texturas originais.", u8"Geen pakket in userdata/textures/: originele texturen.", u8"Brak pakietu w userdata/textures/: oryginalne tekstury.", u8"В userdata/textures/ нет пакета: исходные текстуры." },
    { u8"Refaire le pack HD...", u8"Rebuild HD pack...", u8"HD-Paket neu erstellen...", u8"Rehacer el pack HD...", u8"Rifai il pacchetto HD...", u8"Refazer o pacote HD...", u8"HD-pakket opnieuw maken...", u8"Utwórz pakiet HD ponownie...", u8"Пересоздать HD-пакет..." },
    { u8"Créer le pack HD...", u8"Create HD pack...", u8"HD-Paket erstellen...", u8"Crear el pack HD...", u8"Crea il pacchetto HD...", u8"Criar o pacote HD...", u8"HD-pakket maken...", u8"Utwórz pakiet HD...", u8"Создать HD-пакет..." },
    { u8"Créer le pack HD", u8"Create HD pack", u8"HD-Paket erstellen", u8"Crear el pack HD", u8"Crea il pacchetto HD", u8"Criar o pacote HD", u8"HD-pakket maken", u8"Utwórz pakiet HD", u8"Создать HD-пакет" },
    { u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} Min. {2} s)", u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} min {2} s)", u8"{0} %  ({1} мин {2} с)" },
    { u8"Arrêter", u8"Stop", u8"Anhalten", u8"Detener", u8"Ferma", u8"Parar", u8"Stoppen", u8"Zatrzymaj", u8"Остановить" },
    { u8"Arrêt en cours...", u8"Stopping...", u8"Wird angehalten...", u8"Deteniendo...", u8"Arresto in corso...", u8"Parando...", u8"Bezig met stoppen...", u8"Zatrzymywanie...", u8"Остановка..." },
    { u8"Le pack HD est fabriqué sur ce PC, à partir de ta ROM :", u8"The HD pack is built on this PC, from your ROM:", u8"Das HD-Paket wird auf diesem PC aus deiner ROM erstellt:", u8"El pack HD se crea en este PC a partir de tu ROM:", u8"Il pacchetto HD viene creato su questo PC a partire dalla tua ROM:", u8"O pacote HD é criado neste PC a partir da sua ROM:", u8"Het HD-pakket wordt op deze pc gemaakt van je ROM:", u8"Pakiet HD jest tworzony na tym komputerze z twojego ROM-u:", u8"HD-пакет создаётся на этом компьютере из вашего ROM:" },
    { u8"le jeu se lance tout seul plusieurs fois, en arrière-plan, pour visiter toutes les pistes, voitures et menus (environ 15 à 30 min) ;", u8"the game starts by itself several times, in the background, to visit every track, car and menu (about 15 to 30 min);", u8"das Spiel startet mehrmals von selbst im Hintergrund, um alle Strecken, Autos und Menüs zu besuchen (etwa 15 bis 30 Min.);", u8"el juego se inicia solo varias veces, en segundo plano, para recorrer todas las pistas, coches y menús (unos 15 a 30 min);", u8"il gioco si avvia da solo più volte, in background, per visitare tutte le piste, le auto e i menu (circa 15-30 min);", u8"o jogo inicia sozinho várias vezes, em segundo plano, para visitar todas as pistas, carros e menus (cerca de 15 a 30 min);", u8"het spel start meerdere keren vanzelf op de achtergrond om alle circuits, auto's en menu's te bezoeken (ongeveer 15 tot 30 min);", u8"gra uruchamia się sama kilka razy w tle, aby odwiedzić wszystkie trasy, samochody i menu (około 15–30 min);", u8"игра несколько раз сама запускается в фоне, чтобы пройти все трассы, машины и меню (примерно 15–30 мин);" },
    { u8"puis l'IA agrandit chaque texture (quelques minutes, carte graphique compatible Vulkan).", u8"then the AI upscales every texture (a few minutes, Vulkan-capable graphics card).", u8"dann vergrößert die KI jede Textur (einige Minuten, Vulkan-fähige Grafikkarte).", u8"luego la IA amplía cada textura (unos minutos, tarjeta gráfica compatible con Vulkan).", u8"poi l'IA ingrandisce ogni texture (qualche minuto, scheda grafica compatibile con Vulkan).", u8"depois a IA amplia cada textura (alguns minutos, placa de vídeo compatível com Vulkan).", u8"daarna vergroot de AI elke textuur (enkele minuten, videokaart met Vulkan-ondersteuning).", u8"następnie SI powiększa każdą teksturę (kilka minut, karta graficzna z obsługą Vulkan).", u8"затем ИИ увеличивает каждую текстуру (несколько минут, видеокарта с поддержкой Vulkan)." },
    { u8"Outil d'IA introuvable (dossier realesrgan à côté du jeu) : les textures seront seulement agrandies, sans IA.", u8"AI tool not found (realesrgan folder next to the game): textures will only be enlarged, without AI.", u8"KI-Werkzeug nicht gefunden (Ordner realesrgan neben dem Spiel): Texturen werden nur vergrößert, ohne KI.", u8"Herramienta de IA no encontrada (carpeta realesrgan junto al juego): las texturas solo se ampliarán, sin IA.", u8"Strumento IA non trovato (cartella realesrgan accanto al gioco): le texture saranno solo ingrandite, senza IA.", u8"Ferramenta de IA não encontrada (pasta realesrgan ao lado do jogo): as texturas só serão ampliadas, sem IA.", u8"AI-hulpmiddel niet gevonden (map realesrgan naast het spel): texturen worden alleen vergroot, zonder AI.", u8"Nie znaleziono narzędzia SI (folder realesrgan obok gry): tekstury zostaną tylko powiększone, bez SI.", u8"Инструмент ИИ не найден (папка realesrgan рядом с игрой): текстуры будут просто увеличены, без ИИ." },
    { u8"Le pack actuel (userdata/textures) sera remplacé.", u8"The current pack (userdata/textures) will be replaced.", u8"Das aktuelle Paket (userdata/textures) wird ersetzt.", u8"El pack actual (userdata/textures) será reemplazado.", u8"Il pacchetto attuale (userdata/textures) sarà sostituito.", u8"O pacote atual (userdata/textures) será substituído.", u8"Het huidige pakket (userdata/textures) wordt vervangen.", u8"Obecny pakiet (userdata/textures) zostanie zastąpiony.", u8"Текущий пакет (userdata/textures) будет заменён." },
    { u8"Le PC reste utilisable, mais il travaille beaucoup pendant ce temps. Les images obtenues viennent de la ROM : ne les partage pas.", u8"The PC stays usable, but it works hard in the meantime. The resulting images come from the ROM: do not share them.", u8"Der PC bleibt benutzbar, arbeitet in dieser Zeit aber viel. Die erzeugten Bilder stammen aus der ROM: Teile sie nicht.", u8"El PC sigue siendo utilizable, pero trabaja mucho mientras tanto. Las imágenes obtenidas provienen de la ROM: no las compartas.", u8"Il PC resta utilizzabile, ma nel frattempo lavora molto. Le immagini ottenute provengono dalla ROM: non condividerle.", u8"O PC continua utilizável, mas trabalha bastante nesse tempo. As imagens obtidas vêm da ROM: não as compartilhe.", u8"De pc blijft bruikbaar, maar werkt in de tussentijd hard. De verkregen afbeeldingen komen uit de ROM: deel ze niet.", u8"Komputer pozostaje używalny, ale w tym czasie mocno pracuje. Uzyskane obrazy pochodzą z ROM-u: nie udostępniaj ich.", u8"Компьютером можно пользоваться, но в это время он сильно загружен. Полученные изображения взяты из ROM: не распространяйте их." },
    { u8"Commencer", u8"Start", u8"Starten", u8"Comenzar", u8"Inizia", u8"Começar", u8"Starten", u8"Rozpocznij", u8"Начать" },
    { u8"Annuler", u8"Cancel", u8"Abbrechen", u8"Cancelar", u8"Annulla", u8"Cancelar", u8"Annuleren", u8"Anuluj", u8"Отмена" },
    { u8"Dossier...", u8"Folder...", u8"Ordner...", u8"Carpeta...", u8"Cartella...", u8"Pasta...", u8"Map...", u8"Folder...", u8"Папка..." },
    { u8"Fichier .rtz...", u8".rtz file...", u8".rtz-Datei...", u8"Archivo .rtz...", u8"File .rtz...", u8"Arquivo .rtz...", u8".rtz-bestand...", u8"Plik .rtz...", u8"Файл .rtz..." },
    { u8"Pack RT64", u8"RT64 pack", u8"RT64-Paket", u8"Pack RT64", u8"Pacchetto RT64", u8"Pacote RT64", u8"RT64-pakket", u8"Pakiet RT64", u8"Пакет RT64" },
    { u8"(aucun pack choisi)", u8"(no pack chosen)", u8"(kein Paket gewählt)", u8"(ningún pack elegido)", u8"(nessun pacchetto scelto)", u8"(nenhum pacote escolhido)", u8"(geen pakket gekozen)", u8"(nie wybrano pakietu)", u8"(пакет не выбран)" },
    { u8"Contrôles", u8"Controls", u8"Steuerung", u8"Controles", u8"Comandi", u8"Controles", u8"Besturing", u8"Sterowanie", u8"Управление" },
    { u8"Clavier", u8"Keyboard", u8"Tastatur", u8"Teclado", u8"Tastiera", u8"Teclado", u8"Toetsenbord", u8"Klawiatura", u8"Клавиатура" },
    { u8"Joueur {0}", u8"Player {0}", u8"Spieler {0}", u8"Jugador {0}", u8"Giocatore {0}", u8"Jogador {0}", u8"Speler {0}", u8"Gracz {0}", u8"Игрок {0}" },
    { u8"En cours de partie, F5 à F8 donnent le clavier au joueur 1 à 4.", u8"While playing, F5 to F8 give the keyboard to player 1 to 4.", u8"Im Spiel geben F5 bis F8 die Tastatur an Spieler 1 bis 4.", u8"Durante la partida, F5 a F8 asignan el teclado al jugador 1 a 4.", u8"Durante il gioco, F5-F8 assegnano la tastiera al giocatore 1-4.", u8"Durante o jogo, F5 a F8 passam o teclado para o jogador 1 a 4.", u8"Tijdens het spelen geven F5 tot F8 het toetsenbord aan speler 1 tot 4.", u8"W trakcie gry F5–F8 przypisują klawiaturę graczowi 1–4.", u8"Во время игры F5–F8 передают клавиатуру игроку 1–4." },
    { u8"Manette {0} : {1}", u8"Controller {0}: {1}", u8"Controller {0}: {1}", u8"Mando {0}: {1}", u8"Controller {0}: {1}", u8"Controle {0}: {1}", u8"Controller {0}: {1}", u8"Kontroler {0}: {1}", u8"Геймпад {0}: {1}" },
    { u8"Aucune manette branchée (elles peuvent être branchées plus tard).", u8"No controller connected (you can connect them later).", u8"Kein Controller angeschlossen (kann später angeschlossen werden).", u8"Ningún mando conectado (se pueden conectar más tarde).", u8"Nessun controller collegato (si possono collegare dopo).", u8"Nenhum controle conectado (podem ser conectados depois).", u8"Geen controller aangesloten (kan later worden aangesloten).", u8"Brak podłączonego kontrolera (można podłączyć później).", u8"Геймпады не подключены (их можно подключить позже)." },
    { u8"Les manettes deviennent les joueurs 1 à 4 dans l'ordre de branchement.", u8"Controllers become players 1 to 4 in the order they are connected.", u8"Controller werden in der Reihenfolge des Anschließens zu Spieler 1 bis 4.", u8"Los mandos pasan a ser los jugadores 1 a 4 en el orden de conexión.", u8"I controller diventano i giocatori 1-4 nell'ordine di collegamento.", u8"Os controles viram os jogadores 1 a 4 na ordem em que são conectados.", u8"Controllers worden speler 1 tot 4 in de volgorde van aansluiten.", u8"Kontrolery stają się graczami 1–4 w kolejności podłączenia.", u8"Геймпады становятся игроками 1–4 в порядке подключения." },
    { u8"Entrée", u8"Enter", u8"Eingabe", u8"Intro", u8"Invio", u8"Enter", u8"Enter", u8"Enter", u8"Enter" },
    { u8"croix", u8"D-pad", u8"Steuerkreuz", u8"cruceta", u8"croce direzionale", u8"direcional", u8"D-pad", u8"krzyżak", u8"крестовина" },
    { u8"F5 à F8 : clavier au joueur 1 à 4    F11 : plein écran", u8"F5 to F8: keyboard to player 1 to 4    F11: fullscreen", u8"F5 bis F8: Tastatur an Spieler 1 bis 4    F11: Vollbild", u8"F5 a F8: teclado al jugador 1 a 4    F11: pantalla completa", u8"F5-F8: tastiera al giocatore 1-4    F11: schermo intero", u8"F5 a F8: teclado para o jogador 1 a 4    F11: tela cheia", u8"F5 tot F8: toetsenbord naar speler 1 tot 4    F11: volledig scherm", u8"F5–F8: klawiatura dla gracza 1–4    F11: pełny ekran", u8"F5–F8: клавиатура игроку 1–4    F11: полный экран" },
    { u8"Afficher ce launcher au démarrage", u8"Show this launcher at startup", u8"Diesen Launcher beim Start anzeigen", u8"Mostrar este launcher al iniciar", u8"Mostra questo launcher all'avvio", u8"Mostrar este launcher ao iniciar", u8"Deze launcher bij het opstarten tonen", u8"Pokazuj ten launcher przy uruchomieniu", u8"Показывать лаунчер при запуске" },
    { u8"Sinon, maintenir Maj au lancement pour le rouvrir.", u8"Otherwise, hold Shift at startup to reopen it.", u8"Andernfalls beim Start Umschalt gedrückt halten, um ihn wieder zu öffnen.", u8"Si no, mantén Mayús al iniciar para volver a abrirlo.", u8"Altrimenti, tieni premuto Maiusc all'avvio per riaprirlo.", u8"Caso contrário, segure Shift ao iniciar para reabri-lo.", u8"Houd anders Shift ingedrukt bij het opstarten om hem weer te openen.", u8"W przeciwnym razie przytrzymaj Shift przy uruchomieniu, aby go otworzyć.", u8"Иначе удерживайте Shift при запуске, чтобы открыть его снова." },
    { u8"Réglages par défaut", u8"Default settings", u8"Standardeinstellungen", u8"Valores predeterminados", u8"Impostazioni predefinite", u8"Configurações padrão", u8"Standaardinstellingen", u8"Ustawienia domyślne", u8"По умолчанию" },
    { u8"Quitter", u8"Quit", u8"Beenden", u8"Salir", u8"Esci", u8"Sair", u8"Afsluiten", u8"Wyjdź", u8"Выход" },
    { u8"Jouer", u8"Play", u8"Spielen", u8"Jugar", u8"Gioca", u8"Jogar", u8"Spelen", u8"Graj", u8"Играть" },
    { u8"Entrée ou Start : jouer", u8"Enter or Start: play", u8"Eingabe oder Start: spielen", u8"Intro o Start: jugar", u8"Invio o Start: gioca", u8"Enter ou Start: jogar", u8"Enter of Start: spelen", u8"Enter lub Start: graj", u8"Enter или Start: играть" },
    { u8"Langue", u8"Language", u8"Sprache", u8"Idioma", u8"Lingua", u8"Idioma", u8"Taal", u8"Język", u8"Язык" },
    { u8"Préparation", u8"Preparing", u8"Vorbereitung", u8"Preparando", u8"Preparazione", u8"Preparando", u8"Voorbereiden", u8"Przygotowanie", u8"Подготовка" },
    { u8"Extraction des textures : {0} / {1} parties jouées", u8"Extracting textures: {0} / {1} sessions played", u8"Texturen werden extrahiert: {0} / {1} Durchläufe gespielt", u8"Extrayendo texturas: {0} / {1} partidas jugadas", u8"Estrazione delle texture: {0} / {1} partite giocate", u8"Extraindo texturas: {0} / {1} partidas jogadas", u8"Texturen extraheren: {0} / {1} sessies gespeeld", u8"Wyodrębnianie tekstur: rozegrano {0} / {1}", u8"Извлечение текстур: сыграно {0} / {1}" },
    { u8"Lecture des textures", u8"Reading textures", u8"Texturen werden gelesen", u8"Leyendo texturas", u8"Lettura delle texture", u8"Lendo texturas", u8"Texturen lezen", u8"Odczyt tekstur", u8"Чтение текстур" },
    { u8"Analyse (mipmaps, raccords)", u8"Analysis (mipmaps, seams)", u8"Analyse (Mipmaps, Übergänge)", u8"Análisis (mipmaps, uniones)", u8"Analisi (mipmap, giunture)", u8"Análise (mipmaps, emendas)", u8"Analyse (mipmaps, naden)", u8"Analiza (mipmapy, łączenia)", u8"Анализ (MIP-уровни, стыки)" },
    { u8"Préparation de l'IA", u8"Preparing the AI", u8"KI wird vorbereitet", u8"Preparando la IA", u8"Preparazione dell'IA", u8"Preparando a IA", u8"AI voorbereiden", u8"Przygotowanie SI", u8"Подготовка ИИ" },
    { u8"Agrandissement par IA ({0} images)", u8"AI upscaling ({0} images)", u8"KI-Vergrößerung ({0} Bilder)", u8"Ampliación por IA ({0} imágenes)", u8"Ingrandimento con IA ({0} immagini)", u8"Ampliação por IA ({0} imagens)", u8"AI-vergroting ({0} afbeeldingen)", u8"Powiększanie SI ({0} obrazów)", u8"Увеличение ИИ ({0} изображений)" },
    { u8"Assemblage des textures", u8"Assembling textures", u8"Texturen werden zusammengesetzt", u8"Ensamblando texturas", u8"Assemblaggio delle texture", u8"Montando texturas", u8"Texturen samenstellen", u8"Składanie tekstur", u8"Сборка текстур" },
    { u8"Niveaux réduits (mipmaps)", u8"Reduced levels (mipmaps)", u8"Verkleinerte Stufen (Mipmaps)", u8"Niveles reducidos (mipmaps)", u8"Livelli ridotti (mipmap)", u8"Níveis reduzidos (mipmaps)", u8"Verkleinde niveaus (mipmaps)", u8"Poziomy zmniejszone (mipmapy)", u8"Уменьшенные уровни (MIP)" },
    { u8"Index du pack", u8"Pack index", u8"Paketindex", u8"Índice del pack", u8"Indice del pacchetto", u8"Índice do pacote", u8"Pakketindex", u8"Indeks pakietu", u8"Индекс пакета" },
    { u8"Terminé", u8"Done", u8"Fertig", u8"Terminado", u8"Completato", u8"Concluído", u8"Klaar", u8"Gotowe", u8"Готово" },
    { u8"Fabrication arrêtée.", u8"Build stopped.", u8"Erstellung angehalten.", u8"Creación detenida.", u8"Creazione interrotta.", u8"Criação interrompida.", u8"Maken gestopt.", u8"Tworzenie zatrzymane.", u8"Создание остановлено." },
    { u8"Extraction impossible : {0}", u8"Extraction failed: {0}", u8"Extraktion fehlgeschlagen: {0}", u8"No se pudo extraer: {0}", u8"Estrazione non riuscita: {0}", u8"Falha na extração: {0}", u8"Extractie mislukt: {0}", u8"Wyodrębnianie nie powiodło się: {0}", u8"Ошибка извлечения: {0}" },
    { u8"Fabrication impossible : {0}", u8"Build failed: {0}", u8"Erstellung fehlgeschlagen: {0}", u8"No se pudo crear: {0}", u8"Creazione non riuscita: {0}", u8"Falha na criação: {0}", u8"Maken mislukt: {0}", u8"Tworzenie nie powiodło się: {0}", u8"Ошибка создания: {0}" },
    { u8"Pack fabriqué dans {0}, mais userdata/textures n'a pas pu être remplacé.", u8"Pack built in {0}, but userdata/textures could not be replaced.", u8"Paket in {0} erstellt, aber userdata/textures konnte nicht ersetzt werden.", u8"Pack creado en {0}, pero no se pudo reemplazar userdata/textures.", u8"Pacchetto creato in {0}, ma non è stato possibile sostituire userdata/textures.", u8"Pacote criado em {0}, mas não foi possível substituir userdata/textures.", u8"Pakket gemaakt in {0}, maar userdata/textures kon niet worden vervangen.", u8"Pakiet utworzono w {0}, ale nie udało się zastąpić userdata/textures.", u8"Пакет создан в {0}, но заменить userdata/textures не удалось." },
    { u8"Pack HD créé en {0} min.", u8"HD pack created in {0} min.", u8"HD-Paket in {0} Min. erstellt.", u8"Pack HD creado en {0} min.", u8"Pacchetto HD creato in {0} min.", u8"Pacote HD criado em {0} min.", u8"HD-pakket gemaakt in {0} min.", u8"Pakiet HD utworzony w {0} min.", u8"HD-пакет создан за {0} мин." },
    { u8"Pack HD créé en {0} min (sans IA : outil realesrgan absent, agrandissement simple).", u8"HD pack created in {0} min (without AI: realesrgan tool missing, simple enlargement).", u8"HD-Paket in {0} Min. erstellt (ohne KI: Werkzeug realesrgan fehlt, einfache Vergrößerung).", u8"Pack HD creado en {0} min (sin IA: falta la herramienta realesrgan, ampliación simple).", u8"Pacchetto HD creato in {0} min (senza IA: strumento realesrgan mancante, ingrandimento semplice).", u8"Pacote HD criado em {0} min (sem IA: ferramenta realesrgan ausente, ampliação simples).", u8"HD-pakket gemaakt in {0} min (zonder AI: hulpmiddel realesrgan ontbreekt, eenvoudige vergroting).", u8"Pakiet HD utworzony w {0} min (bez SI: brak narzędzia realesrgan, zwykłe powiększenie).", u8"HD-пакет создан за {0} мин (без ИИ: нет инструмента realesrgan, простое увеличение)." },
    { u8"Son", u8"Sound", u8"Ton", u8"Sonido", u8"Audio", u8"Som", u8"Geluid", u8"Dźwięk", u8"Звук" },
    { u8"Volume", u8"Volume", u8"Lautstärke", u8"Volumen", u8"Volume", u8"Volume", u8"Volume", u8"Głośność", u8"Громкость" },
    { u8"Commandes", u8"Controls", u8"Tastenbelegung", u8"Controles", u8"Comandi", u8"Comandos", u8"Besturing", u8"Przypisanie przycisków", u8"Назначение кнопок" },
    { u8"Commande", u8"Action", u8"Aktion", u8"Acción", u8"Azione", u8"Ação", u8"Actie", u8"Akcja", u8"Действие" },
    { u8"Manette", u8"Controller", u8"Controller", u8"Mando", u8"Controller", u8"Controle", u8"Controller", u8"Kontroler", u8"Геймпад" },
    { u8"Par défaut", u8"Defaults", u8"Standard", u8"Predeterminado", u8"Predefiniti", u8"Padrão", u8"Standaard", u8"Domyślne", u8"По умолчанию" },
    { u8"Appuie sur une touche du clavier.", u8"Press a key on the keyboard.", u8"Drücke eine Taste auf der Tastatur.", u8"Pulsa una tecla del teclado.", u8"Premi un tasto della tastiera.", u8"Pressione uma tecla do teclado.", u8"Druk op een toets van het toetsenbord.", u8"Naciśnij klawisz na klawiaturze.", u8"Нажмите клавишу на клавиатуре." },
    { u8"Appuie sur un bouton de la manette ou pousse un stick.", u8"Press a controller button or push a stick.", u8"Drücke eine Controller-Taste oder bewege einen Stick.", u8"Pulsa un botón del mando o mueve un stick.", u8"Premi un pulsante del controller o muovi uno stick.", u8"Pressione um botão do controle ou mova um analógico.", u8"Druk op een controllerknop of beweeg een stick.", u8"Naciśnij przycisk kontrolera lub wychyl gałkę.", u8"Нажмите кнопку геймпада или отклоните стик." },
    { u8"Échap : annuler    Suppr : effacer", u8"Esc: cancel    Del: clear", u8"Esc: abbrechen    Entf: löschen", u8"Esc: cancelar    Supr: borrar", u8"Esc: annulla    Canc: cancella", u8"Esc: cancelar    Del: apagar", u8"Esc: annuleren    Del: wissen", u8"Esc: anuluj    Del: wyczyść", u8"Esc: отмена    Del: очистить" },
    { u8"Back : annuler    Suppr : effacer", u8"Back: cancel    Del: clear", u8"Back: abbrechen    Entf: löschen", u8"Back: cancelar    Supr: borrar", u8"Back: annulla    Canc: cancella", u8"Back: cancelar    Del: apagar", u8"Back: annuleren    Del: wissen", u8"Back: anuluj    Del: wyczyść", u8"Back: отмена    Del: очистить" },
    { u8"En jeu, Échap ou Back : pause et réglages", u8"In game, Esc or Back: pause and settings", u8"Im Spiel, Esc oder Back: Pause und Einstellungen", u8"En el juego, Esc o Back: pausa y ajustes", u8"In gioco, Esc o Back: pausa e impostazioni", u8"No jogo, Esc ou Back: pausa e configurações", u8"In het spel, Esc of Back: pauze en instellingen", u8"W grze Esc lub Back: pauza i ustawienia", u8"В игре Esc или Back: пауза и настройки" },
    { u8"Pause", u8"Paused", u8"Pause", u8"Pausa", u8"Pausa", u8"Pausa", u8"Pauze", u8"Pauza", u8"Пауза" },
    { u8"Graphismes", u8"Graphics", u8"Grafik", u8"Gráficos", u8"Grafica", u8"Gráficos", u8"Graphics", u8"Grafika", u8"Графика" },
    { u8"Reprendre", u8"Resume", u8"Fortsetzen", u8"Reanudar", u8"Riprendi", u8"Continuar", u8"Hervatten", u8"Wznów", u8"Продолжить" },
    { u8"Quitter le jeu", u8"Quit game", u8"Spiel beenden", u8"Salir del juego", u8"Esci dal gioco", u8"Sair do jogo", u8"Spel afsluiten", u8"Wyjdź z gry", u8"Выйти из игры" },
    { u8"Échap ou Back : reprendre", u8"Esc or Back: resume", u8"Esc oder Back: fortsetzen", u8"Esc o Back: reanudar", u8"Esc o Back: riprendi", u8"Esc ou Back: continuar", u8"Esc of Back: hervatten", u8"Esc lub Back: wznów", u8"Esc или Back: продолжить" },
    { u8"Quitter le jeu ? La course en cours sera perdue.", u8"Quit the game? The current race will be lost.", u8"Spiel beenden? Das laufende Rennen geht verloren.", u8"¿Salir del juego? Se perderá la carrera en curso.", u8"Uscire dal gioco? La gara in corso andrà persa.", u8"Sair do jogo? A corrida atual será perdida.", u8"Het spel afsluiten? De huidige race gaat verloren.", u8"Wyjść z gry? Bieżący wyścig zostanie utracony.", u8"Выйти из игры? Текущая гонка будет потеряна." },
};

const char* as_char(const char8_t* s) { return reinterpret_cast<const char*>(s); }

const std::unordered_map<std::string_view, const Row*>& table() {
    static const std::unordered_map<std::string_view, const Row*> t = [] {
        std::unordered_map<std::string_view, const Row*> m;
        for (const Row& r : kRows) m.emplace(as_char(r[0]), &r);
        return m;
    }();
    return t;
}

struct Info { const char* code; const char8_t* name; };
const Info kInfo[kLangs] = {
    { "fr", u8"Français" }, { "en", u8"English" }, { "de", u8"Deutsch" }, { "es", u8"Español" },
    { "it", u8"Italiano" }, { "pt-BR", u8"Português (Brasil)" }, { "nl", u8"Nederlands" }, { "pl", u8"Polski" },
    { "ru", u8"Русский" },
};

Lang g_lang = Lang::Fr;

} // namespace

const char* code(Lang l) { return kInfo[static_cast<int>(l)].code; }
const char* native_name(Lang l) { return as_char(kInfo[static_cast<int>(l)].name); }

Lang system_language() {
#if defined(_WIN32)
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
        case LANG_FRENCH: return Lang::Fr;
        case LANG_GERMAN: return Lang::De;
        case LANG_SPANISH: return Lang::Es;
        case LANG_ITALIAN: return Lang::It;
        case LANG_PORTUGUESE: return Lang::PtBr;
        case LANG_DUTCH: return Lang::Nl;
        case LANG_POLISH: return Lang::Pl;
        case LANG_RUSSIAN: return Lang::Ru;
        default: return Lang::En;
    }
#else
    return Lang::En;
#endif
}

Lang from_code(const std::string& c) {
    for (int i = 0; i < kLangs; i++) {
        if (c == kInfo[i].code) return static_cast<Lang>(i);
    }
    return system_language(); // vide ou inconnu : langue de Windows
}

void set_language(Lang l) { g_lang = l; }
Lang language() { return g_lang; }

const char* tr(const char* fr) {
    const auto& t = table();
    const auto it = t.find(fr);
    if (it == t.end()) {
        static std::unordered_set<std::string> reported;
        if (reported.insert(fr).second) std::fprintf(stderr, "[tgo] Launcher : texte non traduit : %s\n", fr);
        return fr;
    }
    return as_char((*it->second)[static_cast<int>(g_lang)]);
}

const char* tr_or_same(const char* text) {
    const auto& t = table();
    const auto it = t.find(text);
    return it == t.end() ? text : as_char((*it->second)[static_cast<int>(g_lang)]);
}

std::string trf(const char* fr, std::initializer_list<std::string> args) {
    std::string s = tr(fr);
    int i = 0;
    for (const std::string& a : args) {
        const std::string mark = "{" + std::to_string(i++) + "}";
        for (size_t pos = s.find(mark); pos != std::string::npos; pos = s.find(mark, pos + a.size())) {
            s.replace(pos, mark.size(), a);
        }
    }
    return s;
}

} // namespace tgo::launcher::i18n
