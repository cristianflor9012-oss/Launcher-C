#include "assets/LanguageManager.hpp"
#include "core/Logger.hpp"

#include <fstream>
#include <nlohmann/json.hpp>
#include <random>

namespace mc {

namespace {

int langIndex(const std::string& code) {
    if (code == "en_us") return 0;
    if (code == "es_es") return 1;
    if (code == "pt_br" || code == "pt_pt") return 2;
    if (code == "fr_fr") return 3;
    if (code == "de_de") return 4;
    return 0;
}

struct UiEntry {
    const char* key;
    const char* vals[5]; // 0=en_us, 1=es_es, 2=pt_br, 3=fr_fr, 4=de_de
};

const UiEntry kUiTable[] = {
    {"menu.singleplayer",       {"Singleplayer", "Un jugador", "Um Jogador", "Solo", "Einzelspieler"}},
    {"menu.multiplayer",        {"Multiplayer", "Multijugador", "Multijogador", "Multijoueur", "Mehrspieler"}},
    {"menu.create_seed",        {"Create World with Seed...", "Crear mundo con semilla...", "Criar Mundo com Semente...", "Créer monde avec graine...", "Welt mit Seed erstellen..."}},
    {"menu.options",            {"Options...", "Opciones...", "Opções...", "Options...", "Optionen..."}},
    {"menu.quit",               {"Quit Game", "Salir", "Sair", "Quitter", "Beenden"}},

    {"selectWorld.title",       {"Select World", "Seleccionar un mundo", "Selecionar Mundo", "Sélectionner un monde", "Welt auswählen"}},
    {"selectWorld.empty",       {"No saved worlds yet.", "No hay mundos guardados todavía.", "Nenhum mundo salvo ainda.", "Aucun monde sauvegardé.", "Noch keine Welten gespeichert."}},
    {"selectWorld.search",      {"Search worlds...", "Buscar mundos...", "Buscar mundos...", "Rechercher des mondes...", "Welten suchen..."}},
    {"selectWorld.select",      {"Play Selected World", "Jugar mundo seleccionado", "Jogar Mundo Selecionado", "Jouer dans ce monde", "Welt spielen"}},
    {"selectWorld.create",      {"Create New World", "Crear mundo nuevo", "Criar Novo Mundo", "Créer un nouveau monde", "Neue Welt erstellen"}},
    {"selectWorld.mode",        {"Mode", "Cambiar modo", "Alterar Modo", "Mode", "Modus"}},
    {"selectWorld.delete",      {"Delete", "Borrar", "Excluir", "Supprimer", "Löschen"}},
    {"selectWorld.recreate",    {"Re-Create", "Re-crear", "Recriar", "Recréer", "Neu erstellen"}},

    {"gui.back",                {"Back", "Volver", "Voltar", "Retour", "Zurück"}},
    {"gui.cancel",              {"Cancel", "Cancelar", "Cancelar", "Annuler", "Abbrechen"}},
    {"gui.done",                {"Done", "Hecho", "Concluído", "Terminé", "Fertig"}},
    {"gui.yes",                 {"YES", "SÍ", "SIM", "OUI", "JA"}},
    {"gui.no",                  {"NO", "NO", "NÃO", "NON", "NEIN"}},
    {"gui.on",                  {"Yes", "Sí", "Sim", "Oui", "Ja"}},
    {"gui.off",                 {"No", "No", "Não", "Non", "Nein"}},

    {"createWorld.title",       {"Create New World", "Crear nuevo mundo", "Criar Novo Mundo", "Créer un nouveau monde", "Neue Welt erstellen"}},
    {"createWorld.defaultName", {"My World", "Mi Mundo", "Meu Mundo", "Mon Monde", "Meine Welt"}},
    {"createWorld.nameLabel",   {"World Name:", "Nombre del mundo:", "Nome do mundo:", "Nom du monde :", "Weltname:"}},
    {"createWorld.seedLabel",   {"Seed (number or text, Cmd+V paste):", "Semilla / Seed (número o texto, Cmd+V pegar):", "Semente / Seed (número ou texto, Cmd+V colar):", "Graine / Seed (nombre ou texte, Cmd+V coller) :", "Seed (Zahl oder Text, Cmd+V einfügen):"}},
    {"createWorld.seedNumeric", {"Numeric seed: ", "Seed numérica: ", "Seed numérica: ", "Graine numérique : ", "Numerischer Seed: "}},
    {"createWorld.mode",        {"Mode: ", "Modo: ", "Modo: ", "Mode : ", "Modus: "}},
    {"createWorld.type",        {"Type: ", "Tipo: ", "Tipo: ", "Type : ", "Typ: "}},
    {"createWorld.keepInv",     {"Keep Inv.: ", "Mantener Inv.: ", "Manter Inv.: ", "Garder inv. : ", "Inv. beh.: "}},
    {"createWorld.bonusChest",  {"Bonus Chest: ", "Cofre inicial: ", "Baú Bônus: ", "Coffre bonus : ", "Starttruhe: "}},
    {"createWorld.create",      {"Create World", "Crear mundo", "Criar Mundo", "Créer le monde", "Welt erstellen"}},

    {"gameMode.survival",     {"Survival", "Supervivencia", "Sobrevivência", "Survie", "Überleben"}},
    {"gameMode.creative",     {"Creative", "Creativo", "Criativo", "Créatif", "Kreativ"}},
    {"gameMode.survivalFull", {"Survival Mode", "Modo Supervivencia", "Modo Sobrevivência", "Mode Survie", "Überlebensmodus"}},
    {"gameMode.creativeFull", {"Creative Mode", "Modo Creativo", "Modo Criativo", "Mode Créatif", "Kreativmodus"}},

    {"worldType.normal",        {"Normal", "Normal", "Normal", "Normal", "Normal"}},
    {"worldType.flat",          {"Superflat", "Plano", "Plano", "Plat", "Flachland"}},
    {"worldType.debug",         {"Debug", "Debug", "Debug", "Débogage", "Debug"}},
    {"worldType.old",           {"Old", "Antiguo", "Antigo", "Ancien", "Alt"}},

    {"pause.title",             {"Game Menu", "Menú del Juego", "Menu do Jogo", "Menu du Jeu", "Spielmenü"}},
    {"pause.resume",            {"Back to Game", "Volver al juego", "Voltar ao Jogo", "Reprendre la partie", "Zurück zum Spiel"}},
    {"pause.switchTo",          {"Switch to ", "Cambiar a ", "Mudar para ", "Passer en ", "Wechseln zu "}},
    {"pause.advancements",      {"Advancements", "Logros", "Conquistas", "Progrès", "Fortschritte"}},
    {"pause.optionsMusic",      {"Options & Music...", "Opciones y Música...", "Opções e Música...", "Options & Musique...", "Optionen & Musik..."}},
    {"pause.disconnect",        {"Disconnect from Server", "Desconectar del Servidor", "Desconectar do Servidor", "Déconnexion", "Verbindung trennen"}},
    {"pause.saveQuit",          {"Save and Quit to Title", "Guardar y Salir al Título", "Salvar e Sair para o Título", "Sauvegarder et quitter", "Speichern und zum Titel"}},

    {"options.title",           {"Options", "Opciones", "Opções", "Options", "Optionen"}},
    {"options.renderDistance",  {"Distance: ", "Distancia: ", "Distância: ", "Distance : ", "Sichtweite: "}},
    {"options.fov",             {"FOV: ", "FOV: ", "FOV: ", "Champ : ", "Sichtfeld: "}},
    {"options.sensitivity",     {"Sensitivity: ", "Sensibilidad: ", "Sensibilidade: ", "Sensibilité : ", "Empfindl.: "}},
    {"options.smoothLighting",  {"Smooth Lighting: ", "Iluminación Suave: ", "Iluminação Suave: ", "Éclairage adouci : ", "Weiches Licht: "}},
    {"options.clouds",          {"Clouds: ", "Nubes: ", "Nuvens: ", "Nuages : ", "Wolken: "}},
    {"options.language",        {"Language: ", "Idioma: ", "Idioma: ", "Langue : ", "Sprache: "}},
    {"options.fullscreen",      {"Fullscreen: ", "Pantalla Completa: ", "Tela Cheia: ", "Plein écran : ", "Vollbild: "}},
    {"options.fpsLimit",        {"Max FPS: ", "Límite FPS: ", "Limite FPS: ", "FPS max : ", "Max. FPS: "}},
    {"options.musicSounds",     {"Music & Sounds", "Música y Sonidos", "Música e Sons", "Musique & Sons", "Musik & Klänge"}},
    {"options.brand",           {"Client Brand: ", "Marca Red: ", "Marca Rede: ", "Marque : ", "Marke: "}},

    {"music.title",             {"Jukebox & Minecraft Audio Explorer", "Jukebox y Explorador de Audio Minecraft", "Jukebox e Explorador de Áudio Minecraft", "Jukebox & Explorateur Audio Minecraft", "Jukebox & Minecraft-Audio-Explorer"}},
    {"music.stopped",           {"Music: Stopped", "Música: Detenida", "Música: Parada", "Musique : Arrêtée", "Musik: Gestoppt"}},
    {"music.playing",           {"Playing: ", "Sonando: ", "Tocando: ", "Lecture : ", "Läuft: "}},
    {"music.tracks",            {"Music & Discs", "Música y Discos", "Música e Discos", "Musique & Disques", "Musik & Platten"}},
    {"music.allSounds",         {"All Sounds", "Todos Sonidos", "Todos os Sons", "Tous les sons", "Alle Klänge"}},
    {"music.resume",            {"Resume", "Reanudar", "Retomar", "Reprendre", "Weiter"}},
    {"music.pause",             {"Pause", "Pausa", "Pausar", "Pause", "Pause"}},
    {"music.next",              {"Next", "Siguiente", "Próxima", "Suivant", "Nächste"}},
    {"music.search",            {"Search: ", "Buscar: ", "Buscar: ", "Rechercher : ", "Suchen: "}},
    {"music.backScroll",        {"Back (Wheel = Scroll)", "Volver (Rueda = Scroll)", "Voltar (Roda = Rolar)", "Retour (Molette = Défiler)", "Zurück (Rad = Scrollen)"}},

    {"container.inventory",     {"Inventory", "Inventario", "Inventário", "Inventaire", "Inventar"}},
    {"container.chest",         {"Chest", "Cofre", "Baú", "Coffre", "Truhe"}},
    {"container.furnace",       {"Furnace", "Horno", "Fornalha", "Fourneau", "Ofen"}},
    {"recipe.search",           {"Search recipe...", "Buscar receta...", "Buscar receita...", "Chercher recette...", "Rezept suchen..."}},
    {"creative.search",         {"Search item...", "Buscar ítem...", "Buscar item...", "Chercher objet...", "Gegenstand suchen..."}},

    {"creative.tab.all",        {"All", "Todo", "Tudo", "Tout", "Alle"}},
    {"creative.tab.blocks",     {"Blocks", "Bloques", "Blocos", "Blocs", "Blöcke"}},
    {"creative.tab.nature",     {"Nature", "Natura", "Natureza", "Nature", "Natur"}},
    {"creative.tab.tools",      {"Tools", "Herram.", "Ferram.", "Outils", "Werkz."}},
    {"creative.tab.items",      {"Items", "Ítems", "Itens", "Objets", "Items"}},
    {"creative.tab.food",       {"Food", "Comida", "Comida", "Nourr.", "Essen"}},
    {"creative.tab.discs",      {"Discs", "Discos", "Discos", "Disques", "Platten"}},

    {"death.title",             {"You Died!", "¡Has muerto!", "Você morreu!", "Vous êtes mort !", "Du bist gestorben!"}},
    {"death.respawn",           {"Respawn", "Reaparecer", "Renascer", "Réapparaître", "Wiederbeleben"}},
    {"death.titleScreen",       {"Title Screen", "Menú Principal", "Menu Principal", "Menu Principal", "Titelbildschirm"}},

    {"mp.title",                {"Multiplayer / Minecraft Java Servers", "Multijugador / Servidores Minecraft Java", "Multijogador / Servidores Minecraft Java", "Multijoueur / Serveurs Minecraft Java", "Mehrspieler / Minecraft Java-Server"}},
    {"mp.nameHint",             {"Name...", "Nombre...", "Nome...", "Nom...", "Name..."}},
    {"mp.addrHint",             {"IP:Port...", "IP:Puerto...", "IP:Porta...", "IP:Port...", "IP:Port..."}},
    {"mp.connect",              {"Join Server", "Conectar al Servidor", "Entrar no Servidor", "Rejoindre", "Server beitreten"}},
    {"mp.delete",               {"Delete", "Eliminar", "Excluir", "Supprimer", "Löschen"}},
    {"mp.server",               {"Server", "Servidor", "Servidor", "Serveur", "Server"}},

    {"credits.skip",            {"[ESC / Enter] Skip  |  [Space / Click] Speed up", "[ESC / Enter] Saltar  |  [Espacio / Clic] Acelerar", "[ESC / Enter] Pular  |  [Espaço / Clique] Acelerar", "[ESC / Enter] Passer  |  [Espace / Clic] Accélérer", "[ESC / Enter] Überspringen  |  [Leertaste / Klick] Schneller"}},
    {"credits.madeWith",        {"Made with Gemini, Claude, Antigravity, Claude code", "Hecho con Gemini, Claude, Antigravity, Claude code", "Feito com Gemini, Claude, Antigravity, Claude code", "Fait avec Gemini, Claude, Antigravity, Claude code", "Erstellt mit Gemini, Claude, Antigravity, Claude code"}},

    {"chat.controls",           {"§7[E] Inventory  [L] Advancements  [T / /] Commands  [M] Music  [N] Next  [F3] Debug", "§7[E] Inventario  [L] Logros  [T / /] Comandos  [M] Música  [N] Siguiente  [F3] Debug", "§7[E] Inventário  [L] Conquistas  [T / /] Comandos  [M] Música  [N] Próxima  [F3] Debug", "§7[E] Inventaire  [L] Progrès  [T / /] Commandes  [M] Musique  [N] Suivant  [F3] Debug", "§7[E] Inventar  [L] Fortschritte  [T / /] Befehle  [M] Musik  [N] Nächste  [F3] Debug"}},
    {"chat.worldLoaded",        {"§aWorld loaded: ", "§aMundo cargado: ", "§aMundo carregado: ", "§aMonde chargé : ", "§aWelt geladen: "}},
    {"chat.invCleared",         {"§aInventory cleared", "§aInventario limpiado", "§aInventário limpo", "§aInventaire vidé", "§aInventar geleert"}},
    {"chat.allAdvancements",    {"§aAll advancements unlocked", "§aTodos los logros desbloqueados", "§aTodas as conquistas desbloqueadas", "§aTous les progrès débloqués", "§aAlle Fortschritte freigeschaltet"}},
    {"chat.gmCreative",         {"§aGame mode: Creative", "§aModo de juego: Creativo", "§aModo de jogo: Criativo", "§aMode de jeu : Créatif", "§aSpielmodus: Kreativ"}},
    {"chat.gmSurvival",         {"§aGame mode: Survival", "§aModo de juego: Supervivencia", "§aModo de jogo: Sobrevivência", "§aMode de jeu : Survie", "§aSpielmodus: Überleben"}},
    {"chat.sound",              {"§aSound: ", "§aSonido: ", "§aSom: ", "§aSon : ", "§aKlang: "}},

    {"adv.back",                {"Back [L/Esc]", "Volver [L/Esc]", "Voltar [L/Esc]", "Retour [L/Échap]", "Zurück [L/Esc]"}},
    {"adv.title",               {"Advancements: ", "Logros: ", "Conquistas: ", "Progrès : ", "Fortschritte: "}},
};

} // namespace

void LanguageManager::init(const std::filesystem::path& mcAssetsDir, const std::string& lang) {
    assetsDir_ = mcAssetsDir;
    loadLangFile("en_us", fallbackTable_);
    setLanguage(lang);

    splashes_.clear();
    std::filesystem::path sp = assetsDir_ / "texts" / "splashes.txt";
    if (std::filesystem::is_regular_file(sp)) {
        std::ifstream in(sp);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) splashes_.push_back(line);
        }
    }
    if (splashes_.empty()) {
        splashes_.push_back("MinecraftXtra C++!");
    }
    Logger::info("LanguageManager loaded (" + currentLang_ + "), " + std::to_string(splashes_.size()) + " splashes");
}

void LanguageManager::loadLangFile(const std::string& langCode, std::unordered_map<std::string, std::string>& out) {
    out.clear();
    std::filesystem::path p = assetsDir_ / "lang" / (langCode + ".json");
    if (!std::filesystem::is_regular_file(p) && langCode == "pt_br") {
        p = assetsDir_ / "lang" / "pt_pt.json";
    }
    if (!std::filesystem::is_regular_file(p)) return;
    try {
        std::ifstream in(p);
        nlohmann::json j;
        in >> j;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it.value().is_string()) {
                out[it.key()] = it.value().get<std::string>();
            }
        }
    } catch (...) {
    }
}

void LanguageManager::setLanguage(const std::string& lang) {
    currentLang_ = lang;
    if (lang == "en_us") {
        activeTable_ = fallbackTable_;
    } else {
        loadLangFile(lang, activeTable_);
    }
}

std::string LanguageManager::translate(const std::string& key, const std::string& fallback) const {
    auto it = activeTable_.find(key);
    if (it != activeTable_.end()) return it->second;
    auto fit = fallbackTable_.find(key);
    if (fit != fallbackTable_.end()) return fit->second;
    return fallback.empty() ? key : fallback;
}

std::string LanguageManager::ui(const std::string& key) const {
    int idx = langIndex(currentLang_);
    for (const auto& e : kUiTable) {
        if (key == e.key) {
            return e.vals[idx];
        }
    }
    return translate(key, key);
}

std::string LanguageManager::languageDisplayName(const std::string& langCode) {
    if (langCode == "en_us") return "English";
    if (langCode == "es_es") return "Español";
    if (langCode == "pt_br" || langCode == "pt_pt") return "Português";
    if (langCode == "fr_fr") return "Français";
    if (langCode == "de_de") return "Deutsch";
    return "English";
}

std::string LanguageManager::nextLanguage(const std::string& langCode) {
    if (langCode == "en_us") return "es_es";
    if (langCode == "es_es") return "pt_br";
    if (langCode == "pt_br" || langCode == "pt_pt") return "fr_fr";
    if (langCode == "fr_fr") return "de_de";
    return "en_us";
}

std::string LanguageManager::getRandomSplash() const {
    if (splashes_.empty()) return "MinecraftXtra!";
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_int_distribution<size_t> dist(0, splashes_.size() - 1);
    return splashes_[dist(rng)];
}

} // namespace mc
