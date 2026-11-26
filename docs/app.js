(() => {
  const I18N = {
    es: {
      nav_launcher: "Lanzador",
      nav_gallery: "Capturas",
      nav_download: "Descargar",
      nav_dimensions: "Dimensiones",
      nav_features: "Motor",
      nav_guide: "Guía",
      nav_faq: "FAQ",
      nav_publish: "Publicar $0",
      nav_cta: "Descargar",
      hero_pill: "Motor Nativo C++20 & OpenGL 4.1 • macOS & Windows",
      hero_desc:
        'Juega sin compilar ni instalar código fuente. Descarga <strong>C Launcher</strong> en <strong>.dmg (macOS)</strong> o <strong>.exe (Windows)</strong>, extrae los recursos desde tu Minecraft Java original con un clic y entra directo a tu mundo en C++20.',
      hero_secondary: "Probar vista del Launcher",
      stat_engine: "Motor voxel nativo",
      stat_blocks: "Bloques e ítems",
      stat_recipes: "Recetas reales JSON",
      stat_biomes_unit: "Biomas",
      stat_dims: "Overworld, Nether y End",
      launcher_title: "Conoce C Launcher por dentro",
      launcher_sub:
        "Haz clic en las pestañas del simulador interactivo para ver cómo funciona el lanzador nativo incluido en el .dmg y .exe.",
      ltab_play: "▶ Jugar",
      ltab_worlds: "Mundos (Java/Bedrock)",
      ltab_resources: "Recursos (.minecraft)",
      ltab_settings: "Ajustes",
      l_worlds_title: "Importa tus Mundos Java & Bedrock",
      l_btn_imp_java: "Importa tu mundo Java",
      l_btn_imp_bedrock: "Importa tu mundo Bedrock",
      l_imp_idle: "Conserva terreno, semilla, cofres, armadura e ítems del jugador.",
      gal_title: "Capturas Reales del Juego y Launcher",
      gal_sub: "Renderizadas directamente por MinecraftXtra (OpenGL 4.1) y C Launcher sin retoques ni montajes.",
      gal_zoom: "Ampliar",
      g0_short: "C++ Edition",
      g1_short: "Overworld",
      g2_short: "The End",
      g3_short: "C Launcher",
      g4_short: "Java / Bedrock",
      l_banner_sub: "Motor Voxel C++20 / OpenGL 4.1 • C++ Edition",
      l_profile_title: "Perfil de Lanzamiento",
      l_user_lbl: "Jugador:",
      l_world_lbl: "Tipo de Mundo Inicial:",
      l_status_ready: "✓ Recursos listos • 1,964 texturas, 1,814 recetas, 5,231 sonidos",
      l_res_title: "Extractor Automático Nativo (zlib C++)",
      l_res_desc:
        "Detecta tu instalación local de Minecraft Java en macOS o Windows y extrae assets/, data/ e índices de audio sin usar Python.",
      l_extract_btn: "Simular extracción",
      l_extract_idle: "Listo para verificar JAR + índices",
      l_extract_done: "✓ 1,964 texturas y 1,814 recetas extraídas",
      l_set_title: "Gráficos y Red Java",
      l_rd_lbl: "Distancia de Renderizado:",
      l_server_lbl: "Servidor Java (Opcional):",
      l_vsync_on: "VSync: Activado",
      l_vsync_off: "VSync: Desactivado",
      l_audio_on: "Audio SDL3: Activado",
      l_audio_off: "Audio SDL3: Silenciado",
      l_sim_btn: "Simular Inicio",
      l_footer_note: 'Incluye el logo procedural "C++ EDITION" y mundos guardados locales.',
      l_play_btn: "OBTENER C LAUNCHER",
      dl_title: "Descarga C Launcher",
      dl_sub: "Paquetes autocontenidos listos para ejecutar sin instalar compiladores ni librerías del sistema.",
      dl_rec: "Recomendado para tu equipo",
      dl_portable: "Portable",
      dl_mac_desc:
        "Contiene C Launcher.app y MinecraftXtra autocontenidos con las 6 librerías dinámicas incluidas (GLFW, SDL3, libpng, Vorbis, Ogg).",
      dl_mac_btn: "Descargar .dmg",
      dl_win_setup_title: "Instalador (.exe)",
      dl_win_exe_desc:
        "Instalador clásico con asistente Inno Setup, accesos directos y detección automática de %APPDATA%\\.minecraft.",
      dl_win_btn: "Descargar .exe",
      dl_win_zip_title: "Paquete Portable (.zip)",
      dl_win_zip_desc:
        "Sin instalación: descomprime la carpeta en cualquier ruta y ejecuta C Launcher.exe con todas sus DLL incluidas.",
      dl_zip_btn: "Descargar .zip",
      dl_gatekeeper_note:
        '<strong>Nota de seguridad (Binarios gratuitos sin certificado de pago):</strong> Al no pagar licencias comerciales de Apple Developer o firmas EV de Windows, en macOS puedes abrir <code>C Launcher.app</code> haciendo clic derecho → <em>Abrir</em> la primera vez (o <code>xattr -cr "/Applications/C Launcher.app"</code>), y en Windows pulsar <em>Más información → Ejecutar de todas formas</em> en SmartScreen.',
      dim_title: "Tres dimensiones completas",
      dim_sub: "Generación de terreno moderna, biomas detallados, cuevas profundas y jefes funcionales.",
      dim_ow_title: "21 biomas y cuevas 1.18+",
      dim_ow_desc:
        "Splines y domain warping, Badlands con capas de terracota, Frozen Ocean con icebergs, cuevas Lush y Dripstone, geodas de amatista, aldeas, mansiones, monumentos, ciudades antiguas y trial chambers.",
      dim_ne_title: "Fortalezas, bastiones y portales",
      dim_ne_desc:
        "Portales de obsidiana encendidos en ambas direcciones con retorno coordinado, vegetación del Nether, lava rápida y estructuras clásicas.",
      dim_ed_title: "End Portal shader & Ender Dragon",
      dim_ed_desc:
        "Shader cósmico paralaje para los portales del End, cristales en torres de obsidiana, combate con el Ender Dragon, End Cities, fuente de salida y créditos finales.",
      feat_title: "Arquitectura del Motor",
      feat_sub: "Escrito desde cero en C++20 optimizado para compilación ligera y alto rendimiento gráfico.",
      f1_t: "Renderizado OpenGL 4.1 Core",
      f1_d: "Chunks 16×256×16 con culling, iluminación suave (AO), luz propagada entre chunks, bloques waterlogged (vallas, escaleras, puertas, losas) y color de bioma en hojas rotas.",
      f2_t: "1,814 recetas y mods en JSON",
      f2_d: "Soporte para mesa de crafteo 3×3, horno, cortapiedras, herrería, 127 logros (Advancements) y carga de mods/datapacks personalizados desde la carpeta mods/.",
      f3_t: "Audio SDL3 y Red Java TCP",
      f3_d: "93 pistas de música y discos Ogg Vorbis más 5,231 sonidos contextuales, junto con cliente multiplayer Java experimental para protocolos 26.4, 1.21.4 y 1.21.1.",
      f4_t: "Importador Java & Bedrock",
      f4_d: "Reconoce carpetas Java (.mca, level.dat, playerdata) y mundos Bedrock (.mcworld y LevelDB) conservando construcciones, seed, ítems, armadura y cofres.",
      f5_t: "Extractor zlib Integrado",
      f5_d: "C Launcher lee directamente los archivos .jar e índices de assets de tu Minecraft Java local sin depender de Python ni herramientas externas.",
      f6_t: "Comandos y Logros",
      f6_d: "Consola de chat completa con /seed, /gamemode, /dim, /locate, /spawn y /advancement, además de libro de recetas interactivo y modo Creativo.",
      guide_title: "Controles, Comandos y Compilación",
      guide_sub: "Todo lo que necesitas para jugar desde el primer minuto o compilar MinecraftXtra en macOS, Linux y Windows.",
      gtab_controls: "Controles",
      gtab_commands: "Comandos (/)",
      gtab_build: "Compilar (CMake)",
      c_move: "Moverse (doble W o Ctrl para correr)",
      c_jump: "Saltar (doble Space para volar en Creativo)",
      c_sneak: "Agacharse / bajar volando",
      c_inv: "Inventario / Modo Creativo",
      c_drop: "Soltar ítem (Shift+Q suelta el stack)",
      c_offhand: "Intercambiar mano secundaria (Offhand)",
      c_adv: "Pantalla de Logros (Advancements)",
      c_chat: "Abrir chat y comandos",
      c_music: "Explorador de música / Siguiente pista",
      c_debug: "Debug / Cambiar cámara / Pantalla completa",
      cmd_hint: "Haz clic en cualquier comando para copiarlo al portapapeles:",
      cmd_gm: "Cambia a Survival o Creative",
      cmd_dim: "Viaja entre dimensiones",
      cmd_seed: "Consulta o cambia la semilla",
      cmd_loc: "Ubica aldeas, fortalezas, etc.",
      cmd_tp: "Teletransporte instantáneo",
      cmd_time: "Controla la hora del mundo",
      cmd_weather: "Cambia el clima",
      cmd_give: "Entrega ítems al jugador",
      cmd_adv: "Desbloquea logros",
      cmd_mods: "Lista mods JSON cargados",
      build_hint: "Compilación nativa con CMake + Ninja (macOS Homebrew / Linux apt):",
      faq_title: "Preguntas Frecuentes",
      faq_sub: "Dudas comunes sobre recursos, seguridad del sistema y compatibilidad.",
      faq1_q: "¿Necesito tener Minecraft: Java Edition instalado?",
      faq1_a: "Sí. Por motivos legales el proyecto no incluye texturas, sonidos ni recetas de Mojang. C Launcher detecta automáticamente tu carpeta local <code>.minecraft</code> y extrae los recursos necesarios en un solo clic.",
      faq2_q: "¿Por qué macOS o Windows muestran un aviso al abrirlo por primera vez?",
      faq2_a: "Es un proyecto gratuito de código abierto sin certificados comerciales de Apple Developer o Microsoft EV. En macOS haz clic derecho → <em>Abrir</em> (o usa <code>xattr -cr</code>), y en Windows pulsa <em>Más información → Ejecutar de todas formas</em>.",
      faq3_q: "¿Cómo añado mis propios mods o recetas personalizadas?",
      faq3_a: "Coloca tus archivos JSON de bloques, ítems y recetas dentro de la carpeta <code>mods/</code> junto al ejecutable. Puedes verificar los mods cargados dentro del juego con el comando <code>/mods</code>.",
      faq4_q: "¿Es compatible con servidores multijugador de Minecraft Java?",
      faq4_a: "Incluye un cliente TCP experimental compatible con protocolos <code>26.4</code>, <code>1.21.4</code> y <code>1.21.1</code>. Puedes indicar la IP y puerto directamente desde la pestaña de Ajustes de C Launcher.",
      pub_title: "Cómo publicar gratis por $0",
      pub_sub: "La verdad transparente sobre dominios .com y cómo lanzar esta misma web en 2 minutos sin gastar un centavo.",
      pub_url_title: "Sobre URLs gratuitas vs CLauncher.com",
      pub_url_desc:
        'Ningún registrador regala un dominio <strong>.com</strong> (cuestan ~$10–$15 USD/año por tasas de registro), pero con esta carpeta <code>docs/</code> puedes publicar tu sitio gratis de por vida, con HTTPS y descargas directas en cualquiera de estas URLs:',
      pill_free: "Gratis $0 (Org GitHub)",
      pill_free2: "Gratis $0 (Cloudflare Pages)",
      pill_free3: "Gratis $0 (Netlify Drop)",
      pill_free4: "Gratis $0 (Open Source)",
      pill_paid: "~$10–15/año (.com)",
      pub_steps_title: "Publicar Web + .dmg + .exe automático",
      pub_steps_desc:
        "Ya configuramos <code>.github/workflows/pages.yml</code> (web gratis) y <code>release.yml</code> (compila el <code>.dmg</code> y el <code>.exe</code> en la nube gratis). Solo sube este proyecto a GitHub:",
      copy_cmd: "Copiar comandos",
      copied_cmd: "✓ ¡Comandos copiados!",
      footer_legal:
        "Código fuente original C++20. Sin assets ni binarios propietarios incluidos; requiere Minecraft Java Edition local para extraer recursos."
    },
    en: {
      nav_launcher: "Launcher",
      nav_gallery: "Screenshots",
      nav_download: "Download",
      nav_dimensions: "Dimensions",
      nav_features: "Engine",
      nav_guide: "Guide",
      nav_faq: "FAQ",
      nav_publish: "Host $0",
      nav_cta: "Download",
      hero_pill: "Native C++20 & OpenGL 4.1 Engine • macOS & Windows",
      hero_desc:
        'Play without compiling source code. Download <strong>C Launcher</strong> for <strong>macOS (.dmg)</strong> or <strong>Windows (.exe)</strong>, extract assets from your legitimate local Minecraft Java installation in one click, and jump straight into C++20 worlds.',
      hero_secondary: "Try Launcher Preview",
      stat_engine: "Native voxel engine",
      stat_blocks: "Blocks & items",
      stat_recipes: "Real JSON recipes",
      stat_biomes_unit: "Biomes",
      stat_dims: "Overworld, Nether & End",
      launcher_title: "Inside C Launcher",
      launcher_sub:
        "Click through the interactive preview tabs to see how the native launcher bundled in the .dmg and .exe works.",
      ltab_play: "▶ Play",
      ltab_worlds: "Worlds (Java/Bedrock)",
      ltab_resources: "Resources (.minecraft)",
      ltab_settings: "Settings",
      l_worlds_title: "Import Java & Bedrock Worlds",
      l_btn_imp_java: "Import Java World",
      l_btn_imp_bedrock: "Import Bedrock World",
      l_imp_idle: "Preserves builds, terrain seed, chests, armor, and player items.",
      gal_title: "Real Game & Launcher Screenshots",
      gal_sub: "Captured directly from MinecraftXtra (OpenGL 4.1) and C Launcher with zero mockups.",
      gal_zoom: "Zoom",
      g0_short: "C++ Edition",
      g1_short: "Overworld",
      g2_short: "The End",
      g3_short: "C Launcher",
      g4_short: "Java / Bedrock",
      l_banner_sub: "C++20 / OpenGL 4.1 Voxel Engine • C++ Edition",
      l_profile_title: "Launch Profile",
      l_user_lbl: "Player:",
      l_world_lbl: "Initial World Type:",
      l_status_ready: "✓ Resources ready • 1,964 textures, 1,814 recipes, 5,231 sounds",
      l_res_title: "Native Automatic Extractor (C++ zlib)",
      l_res_desc:
        "Detects your local Minecraft Java directory on macOS or Windows and extracts assets/, data/, and sound indexes with zero Python dependencies.",
      l_extract_btn: "Simulate extraction",
      l_extract_idle: "Ready to verify JAR + indexes",
      l_extract_done: "✓ 1,964 textures & 1,814 recipes extracted",
      l_set_title: "Graphics & Java Networking",
      l_rd_lbl: "Render Distance:",
      l_server_lbl: "Java Server (Optional):",
      l_vsync_on: "VSync: On",
      l_vsync_off: "VSync: Off",
      l_audio_on: "SDL3 Audio: On",
      l_audio_off: "SDL3 Audio: Muted",
      l_sim_btn: "Simulate Launch",
      l_footer_note: 'Includes procedural "C++ EDITION" title art and local world saves.',
      l_play_btn: "GET C LAUNCHER",
      dl_title: "Download C Launcher",
      dl_sub: "Self-contained packages ready to run without compilers or system dependencies.",
      dl_rec: "Recommended for your OS",
      dl_portable: "Portable",
      dl_mac_desc:
        "Bundles C Launcher.app and MinecraftXtra with all 6 third-party dylibs self-contained (GLFW, SDL3, libpng, Vorbis, Ogg).",
      dl_mac_btn: "Download .dmg",
      dl_win_setup_title: "Installer (.exe)",
      dl_win_exe_desc:
        "Inno Setup wizard installer with Start Menu shortcut and automatic %APPDATA%\\.minecraft detection.",
      dl_win_btn: "Download .exe",
      dl_win_zip_title: "Portable Archive (.zip)",
      dl_win_zip_desc:
        "No install required: extract anywhere and run C Launcher.exe with bundled runtime DLLs.",
      dl_zip_btn: "Download .zip",
      dl_gatekeeper_note:
        '<strong>Security note (Unsigned $0 indie builds):</strong> Without paid Apple Developer or Windows EV certificates, right-click → <em>Open</em> <code>C Launcher.app</code> the first time on macOS (or run <code>xattr -cr "/Applications/C Launcher.app"</code>), and choose <em>More info → Run anyway</em> in Windows SmartScreen.',
      dim_title: "Three Complete Dimensions",
      dim_sub: "Modern terrain generation, rich biomes, deep caves, and working boss progression.",
      dim_ow_title: "21 Biomes & 1.18+ Caves",
      dim_ow_desc:
        "Splines and domain warping, stratified terracotta Badlands, Frozen Ocean icebergs, Lush and Dripstone caves, amethyst geodes, villages, mansions, monuments, ancient cities, and trial chambers.",
      dim_ne_title: "Fortresses, Bastions & Portals",
      dim_ne_desc:
        "Two-way obsidian Nether portals with matched return links, Nether foliage, fast Nether lava, and structures.",
      dim_ed_title: "End Portal Shader & Ender Dragon",
      dim_ed_desc:
        "Parallax cosmic End Portal shader, obsidian pillar crystals, Ender Dragon fight, End Cities, exit fountain, and end credits.",
      feat_title: "Engine Architecture",
      feat_sub: "Written from scratch in C++20 for fast startup and crisp voxel rendering.",
      f1_t: "OpenGL 4.1 Core Renderer",
      f1_d: "16×256×16 chunk meshing with face culling, smooth AO, cross-chunk light propagation, waterlogged blocks (fences, stairs, doors, slabs), and biome-tinted broken leaf particles.",
      f2_t: "1,814 JSON Recipes & Mods",
      f2_d: "3×3 crafting, furnace smelting, stonecutter, smithing table, 127 advancements, and JSON blocks/items/recipes from mods/.",
      f3_t: "SDL3 Audio & Java TCP Net",
      f3_d: "93 Ogg Vorbis music/disc tracks and 5,231 ambient sounds plus experimental Java Edition multiplayer client (26.4, 1.21.4, 1.21.1).",
      f4_t: "Java & Bedrock World Importer",
      f4_d: "Reads Java saves (.mca, level.dat, playerdata) and Bedrock worlds (.mcworld & LevelDB), preserving builds, seeds, items, armor, and chests.",
      f5_t: "Built-in zlib Extractor",
      f5_d: "C Launcher reads .jar archives and asset indexes directly from your local Minecraft Java install with zero Python dependencies.",
      f6_t: "Commands & Advancements",
      f6_d: "Full chat console with /seed, /gamemode, /dim, /locate, /spawn, and /advancement, plus interactive recipe book and Creative mode.",
      guide_title: "Controls, Commands & Building",
      guide_sub: "Everything you need to jump right in or build MinecraftXtra from source on macOS, Linux, and Windows.",
      gtab_controls: "Controls",
      gtab_commands: "Commands (/)",
      gtab_build: "Build (CMake)",
      c_move: "Move (double-tap W or Ctrl to sprint)",
      c_jump: "Jump (double-tap Space to fly in Creative)",
      c_sneak: "Sneak / descend while flying",
      c_inv: "Inventory / Creative menu",
      c_drop: "Drop item (Shift+Q drops full stack)",
      c_offhand: "Swap offhand item",
      c_adv: "Advancements screen",
      c_chat: "Open chat & commands",
      c_music: "Music explorer / Next track",
      c_debug: "Debug overlay / Camera / Fullscreen",
      cmd_hint: "Click any command to copy it to your clipboard:",
      cmd_gm: "Switch Survival or Creative",
      cmd_dim: "Travel between dimensions",
      cmd_seed: "Show or set world seed",
      cmd_loc: "Locate villages, strongholds, etc.",
      cmd_tp: "Instant teleportation",
      cmd_time: "Set world time",
      cmd_weather: "Change weather",
      cmd_give: "Give items to player",
      cmd_adv: "Unlock advancements",
      cmd_mods: "List loaded JSON mods",
      build_hint: "Native build with CMake + Ninja (macOS Homebrew / Linux apt):",
      faq_title: "Frequently Asked Questions",
      faq_sub: "Common questions about assets, OS security warnings, and compatibility.",
      faq1_q: "Do I need Minecraft: Java Edition installed?",
      faq1_a: "Yes. For legal reasons this repository includes zero Mojang textures, sounds, or recipes. C Launcher automatically detects your local <code>.minecraft</code> folder and extracts the needed assets in one click.",
      faq2_q: "Why do macOS or Windows show a security warning on first launch?",
      faq2_a: "This is a free open-source project without paid Apple Developer or Microsoft EV signing certificates. On macOS right-click → <em>Open</em> (or run <code>xattr -cr</code>), and on Windows click <em>More info → Run anyway</em>.",
      faq3_q: "How do I add custom mods or recipes?",
      faq3_a: "Place your custom JSON block, item, and recipe definitions inside the <code>mods/</code> folder next to the executable. Verify loaded mods in-game with <code>/mods</code>.",
      faq4_q: "Does it work with Minecraft Java multiplayer servers?",
      faq4_a: "Yes, it includes an experimental TCP client supporting protocols <code>26.4</code>, <code>1.21.4</code>, and <code>1.21.1</code>. Enter the server address in the C Launcher Settings tab.",
      pub_title: "Publish Free for $0",
      pub_sub: "Transparent breakdown on .com domains vs free live hosting in under 2 minutes.",
      pub_url_title: "Free URLs vs CLauncher.com",
      pub_url_desc:
        "No registrar offers a <strong>.com</strong> domain for free (~$10–$15/yr registry fee), but with this static <code>docs/</code> folder you can go live forever at <strong>$0</strong> with HTTPS and automatic downloads on:",
      pill_free: "Free $0 (GitHub Org)",
      pill_free2: "Free $0 (Cloudflare Pages)",
      pill_free3: "Free $0 (Netlify Drop)",
      pill_free4: "Free $0 (Open Source)",
      pill_paid: "~$10–15/yr (.com)",
      pub_steps_title: "Auto-Publish Web + .dmg + .exe",
      pub_steps_desc:
        "Already wired with <code>.github/workflows/pages.yml</code> (free website) and <code>release.yml</code> (free cloud builds for <code>.dmg</code> and <code>.exe</code>). Push this repo to GitHub:",
      copy_cmd: "Copy commands",
      copied_cmd: "✓ Commands copied!",
      footer_legal:
        "Original C++20 source code. Includes zero Mojang copyrighted assets; requires local Minecraft Java Edition to extract resources."
    }
  };

  const WORLD_TYPES = {
    es: ["Normal (1.18+)", "Plano", "Debug (Muestra)", "Antiguo"],
    en: ["Normal (1.18+)", "Flat", "Debug (Sample)", "Old"]
  };
  const RENDER_DISTS = ["8 Chunks", "10 Chunks", "12 Chunks", "16 Chunks"];
  const GALLERY_SLIDES = [
    {
      src: "./assets/screenshots/title.png",
      title: { es: "Menú Principal — Logo C++ EDITION", en: "Title Screen — C++ EDITION Logo" },
      desc: {
        es: "Logotipo procedural con estilo original sobre el panorama Frozen Ocean en OpenGL 4.1.",
        en: "Procedural C++ EDITION stone logo over the real-time Frozen Ocean OpenGL 4.1 panorama."
      }
    },
    {
      src: "./assets/screenshots/overworld.png",
      title: { es: "Overworld C++20 en tiempo real", en: "Real-Time C++20 Overworld" },
      desc: {
        es: "Terreno generado con 21 biomas, sol, nubes volumétricas, iluminación AO e ítems en hotbar.",
        en: "21-biome terrain generation, sun, 3D clouds, smooth AO lighting, and full HUD hotbar."
      }
    },
    {
      src: "./assets/screenshots/end_dimension.png",
      title: { es: "The End & Ender Dragon", en: "The End & Ender Dragon" },
      desc: {
        es: "Torres de obsidiana con cristales, pelea contra el Ender Dragon, barra de jefe y logros.",
        en: "Obsidian crystal towers, active Ender Dragon fight, boss bar, and advancement toasts."
      }
    },
    {
      src: "./assets/screenshots/launcher_play.png",
      title: { es: "C Launcher — Vista Principal", en: "C Launcher — Home View" },
      desc: {
        es: "Lanzador nativo ligero en C++20 con accesos directos a importar mundos Java y Bedrock.",
        en: "Lightweight C++20 native launcher with quick buttons to import Java and Bedrock worlds."
      }
    },
    {
      src: "./assets/screenshots/launcher_worlds.png",
      title: { es: "Gestor e Importador Java / Bedrock", en: "Java & Bedrock World Importer" },
      desc: {
        es: "Detecta .minecraft/saves, lee .mca, LevelDB/.mcworld, semillas, cofres e inventario del jugador.",
        en: "Auto-scans .minecraft/saves and decodes .mca, LevelDB/.mcworld, seeds, chests, and items."
      }
    }
  ];
  let galleryIdx = 0;

  let lang = (() => {
    try {
      const saved = localStorage.getItem("clauncher_lang");
      if (saved === "es" || saved === "en") return saved;
    } catch (_) {}
    return (navigator.language || "es").toLowerCase().startsWith("es") ? "es" : "en";
  })();

  let worldIdx = 0;
  let rdIdx = 1;
  let vsyncOn = true;
  let audioOn = true;

  function detectPlatform() {
    const ua = navigator.userAgent.toLowerCase();
    const plat = (navigator.platform || "").toLowerCase();
    if (ua.includes("mac") || plat.includes("mac")) return "mac";
    if (ua.includes("win") || plat.includes("win")) return "win";
    return "other";
  }

  const os = detectPlatform();

  function detectGitHubRepo() {
    const urlParams = new URLSearchParams(window.location.search);
    const paramRepo = urlParams.get("repo");
    if (paramRepo && /^[^/]+\/[^/]+$/.test(paramRepo)) return paramRepo;

    const meta = document.querySelector('meta[name="clauncher-repo"]');
    const metaVal = meta ? meta.getAttribute("content").trim() : "";
    if (metaVal && /^[^/]+\/[^/]+$/.test(metaVal)) return metaVal;

    const host = window.location.hostname.toLowerCase();
    if (host.endsWith(".github.io")) {
      const owner = host.slice(0, -".github.io".length);
      const parts = window.location.pathname.split("/").filter(Boolean);
      const repo = parts.length > 0 ? parts[0] : `${owner}.github.io`;
      return `${owner}/${repo}`;
    }
    return "";
  }

  function applyTranslations() {
    const dict = I18N[lang];
    document.documentElement.lang = lang;
    document.querySelectorAll("[data-i18n]").forEach((el) => {
      const key = el.getAttribute("data-i18n");
      if (dict[key] !== undefined) {
        el.innerHTML = dict[key];
      }
    });
    const langBtn = document.getElementById("lang-toggle");
    if (langBtn) langBtn.textContent = lang === "es" ? "EN" : "ES";

    const worldBtn = document.getElementById("mock-world-btn");
    if (worldBtn) worldBtn.textContent = WORLD_TYPES[lang][worldIdx];

    const vsyncBtn = document.getElementById("mock-vsync-btn");
    if (vsyncBtn) vsyncBtn.textContent = dict[vsyncOn ? "l_vsync_on" : "l_vsync_off"];

    const audioBtn = document.getElementById("mock-audio-btn");
    if (audioBtn) audioBtn.textContent = dict[audioOn ? "l_audio_on" : "l_audio_off"];

    updateOsLabels();
    if (typeof renderGallery === "function") renderGallery();
  }

  function updateOsLabels() {
    const primaryBtn = document.getElementById("hero-primary-dl");
    const navBtn = document.getElementById("nav-dl-btn");
    const detectedEl = document.getElementById("hero-detected-os");
    const mcPathEl = document.getElementById("mock-mc-path");

    document.querySelectorAll(".dl-card").forEach((c) => c.classList.remove("recommended"));
    const targetCard = document.querySelector(`.dl-card[data-os="${os === "mac" ? "mac" : "win"}"]`);
    if (targetCard && os !== "other") targetCard.classList.add("recommended");

    if (os === "mac") {
      if (primaryBtn) primaryBtn.textContent = lang === "es" ? "Descargar para macOS (.dmg)" : "Download for macOS (.dmg)";
      if (navBtn) navBtn.textContent = lang === "es" ? "Descargar .dmg" : "Get .dmg";
      if (detectedEl) {
        detectedEl.textContent =
          lang === "es" ? "Sistema detectado: macOS (C_Launcher-macOS.dmg)" : "Detected OS: macOS (C_Launcher-macOS.dmg)";
      }
      if (mcPathEl) mcPathEl.textContent = "~/Library/Application Support/minecraft";
    } else if (os === "win") {
      if (primaryBtn) primaryBtn.textContent = lang === "es" ? "Descargar para Windows (.exe)" : "Download for Windows (.exe)";
      if (navBtn) navBtn.textContent = lang === "es" ? "Descargar .exe" : "Get .exe";
      if (detectedEl) {
        detectedEl.textContent =
          lang === "es"
            ? "Sistema detectado: Windows x64 (C_Launcher-Setup-Windows-x64.exe)"
            : "Detected OS: Windows x64 (C_Launcher-Setup-Windows-x64.exe)";
      }
      if (mcPathEl) mcPathEl.textContent = "%APPDATA%\\.minecraft";
    } else {
      if (primaryBtn) primaryBtn.textContent = lang === "es" ? "Descargar C Launcher" : "Download C Launcher";
      if (navBtn) navBtn.textContent = lang === "es" ? "Descargar" : "Download";
      if (detectedEl) {
        detectedEl.textContent =
          lang === "es"
            ? "Disponible para macOS (.dmg), Windows (.exe / .zip) y Linux (CMake)"
            : "Available for macOS (.dmg), Windows (.exe / .zip), and Linux (CMake)";
      }
    }
  }

  async function wireReleases(repo) {
    const footerRepo = document.getElementById("footer-repo-badge");
    const macLink = document.getElementById("dl-mac-link");
    const winExeLink = document.getElementById("dl-win-exe-link");
    const winZipLink = document.getElementById("dl-win-zip-link");
    const primaryBtn = document.getElementById("hero-primary-dl");
    const pill = document.getElementById("release-pill");

    if (!repo) {
      if (footerRepo) {
        footerRepo.textContent =
          lang === "es" ? "Modo vista previa • Listo para GitHub Pages / Cloudflare Pages ($0)" : "Preview mode • Ready for GitHub Pages / Cloudflare Pages ($0)";
      }
      return;
    }

    const fallbackReleaseUrl = `https://github.com/${repo}/releases/latest`;
    [macLink, winExeLink, winZipLink].forEach((a) => {
      if (a) a.href = fallbackReleaseUrl;
    });
    if (footerRepo) footerRepo.textContent = `GitHub: ${repo}`;

    try {
      const resp = await fetch(`https://api.github.com/repos/${repo}/releases/latest`, {
        headers: { Accept: "application/vnd.github+json" }
      });
      if (!resp.ok) return;
      const data = await resp.json();
      const assets = Array.isArray(data.assets) ? data.assets : [];

      const findAsset = (ext) => assets.find((a) => (a.name || "").toLowerCase().endsWith(ext));
      const dmg = findAsset(".dmg");
      const exe = findAsset(".exe");
      const zip = findAsset(".zip");

      const formatMB = (bytes) => (bytes ? ` (${(bytes / (1024 * 1024)).toFixed(1)} MB)` : "");

      if (dmg && macLink) {
        macLink.href = dmg.browser_download_url;
        const n = document.getElementById("asset-mac-name");
        if (n) n.textContent = `${dmg.name}${formatMB(dmg.size)}`;
      }
      if (exe && winExeLink) {
        winExeLink.href = exe.browser_download_url;
        const n = document.getElementById("asset-win-exe-name");
        if (n) n.textContent = `${exe.name}${formatMB(exe.size)}`;
      }
      if (zip && winZipLink) {
        winZipLink.href = zip.browser_download_url;
        const n = document.getElementById("asset-win-zip-name");
        if (n) n.textContent = `${zip.name}${formatMB(zip.size)}`;
      }
      if (primaryBtn) {
        if (os === "mac" && dmg) primaryBtn.href = dmg.browser_download_url;
        else if (os === "win" && exe) primaryBtn.href = exe.browser_download_url;
        else primaryBtn.href = fallbackReleaseUrl;
      }
      if (pill && data.tag_name) {
        pill.textContent = `C Launcher ${data.tag_name} • C++20 & OpenGL 4.1`;
      }
    } catch (_) {
      // Fall back silently to releases/latest URL.
    }
  }

  // Interactive Launcher Simulator
  document.querySelectorAll(".ltab-btn").forEach((btn) => {
    btn.addEventListener("click", () => {
      document.querySelectorAll(".ltab-btn").forEach((b) => b.classList.remove("active"));
      btn.classList.add("active");
      const tab = btn.getAttribute("data-ltab");
      ["play", "worlds", "resources", "settings"].forEach((id) => {
        const panel = document.getElementById(`ltab-panel-${id}`);
        if (panel) panel.hidden = id !== tab;
      });
    });
  });

  const mockImportStatus = document.getElementById("mock-import-status");
  document.getElementById("mock-import-java-btn")?.addEventListener("click", () => {
    if (!mockImportStatus) return;
    mockImportStatus.textContent =
      lang === "es"
        ? "✓ Java importado: regiones .mca, 12 ítems, armadura y seed copiados a saves/"
        : "✓ Java world imported: .mca regions, 12 items, armor, and seed saved to saves/";
  });
  document.getElementById("mock-import-bedrock-btn")?.addEventListener("click", () => {
    if (!mockImportStatus) return;
    mockImportStatus.textContent =
      lang === "es"
        ? "✓ Bedrock decodificado: LevelDB SubChunks v9, cofres e ítems convertidos a saves/"
        : "✓ Bedrock decoded: LevelDB SubChunks v9, chests, and items converted to saves/";
  });

  // Real Screenshots Gallery & Lightbox
  function renderGallery() {
    const slide = GALLERY_SLIDES[galleryIdx];
    const mainImg = document.getElementById("gallery-main-img");
    const capTitle = document.getElementById("gallery-caption-title");
    const capDesc = document.getElementById("gallery-caption-desc");
    const counter = document.getElementById("gallery-counter");
    if (mainImg && slide) {
      mainImg.src = slide.src;
      mainImg.alt = slide.title[lang];
    }
    if (capTitle && slide) capTitle.textContent = slide.title[lang];
    if (capDesc && slide) capDesc.textContent = slide.desc[lang];
    if (counter) counter.textContent = `${galleryIdx + 1} / ${GALLERY_SLIDES.length}`;
    document.querySelectorAll(".gthumb").forEach((btn, i) => {
      btn.classList.toggle("active", i === galleryIdx);
    });
  }

  document.querySelectorAll(".gthumb").forEach((btn) => {
    btn.addEventListener("click", () => {
      galleryIdx = Number(btn.getAttribute("data-idx") || 0);
      renderGallery();
    });
  });
  document.getElementById("gallery-prev")?.addEventListener("click", () => {
    galleryIdx = (galleryIdx - 1 + GALLERY_SLIDES.length) % GALLERY_SLIDES.length;
    renderGallery();
  });
  document.getElementById("gallery-next")?.addEventListener("click", () => {
    galleryIdx = (galleryIdx + 1) % GALLERY_SLIDES.length;
    renderGallery();
  });

  const lightbox = document.getElementById("lightbox");
  const lightboxImg = document.getElementById("lightbox-img");
  const lightboxCap = document.getElementById("lightbox-caption");
  function openLightbox() {
    const slide = GALLERY_SLIDES[galleryIdx];
    if (!lightbox || !slide) return;
    if (lightboxImg) {
      lightboxImg.src = slide.src;
      lightboxImg.alt = slide.title[lang];
    }
    if (lightboxCap) lightboxCap.textContent = `${slide.title[lang]} — ${slide.desc[lang]}`;
    lightbox.hidden = false;
  }
  function closeLightbox() {
    if (lightbox) lightbox.hidden = true;
  }
  document.getElementById("gallery-main-img")?.addEventListener("click", openLightbox);
  document.getElementById("gallery-zoom")?.addEventListener("click", openLightbox);
  document.getElementById("lightbox-close")?.addEventListener("click", closeLightbox);
  lightbox?.addEventListener("click", (e) => {
    if (e.target === lightbox) closeLightbox();
  });
  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape") closeLightbox();
  });

  const worldBtn = document.getElementById("mock-world-btn");
  if (worldBtn) {
    worldBtn.addEventListener("click", () => {
      worldIdx = (worldIdx + 1) % WORLD_TYPES[lang].length;
      worldBtn.textContent = WORLD_TYPES[lang][worldIdx];
    });
  }

  const rdBtn = document.getElementById("mock-rd-btn");
  if (rdBtn) {
    rdBtn.addEventListener("click", () => {
      rdIdx = (rdIdx + 1) % RENDER_DISTS.length;
      rdBtn.textContent = RENDER_DISTS[rdIdx];
    });
  }

  const vsyncBtn = document.getElementById("mock-vsync-btn");
  if (vsyncBtn) {
    vsyncBtn.addEventListener("click", () => {
      vsyncOn = !vsyncOn;
      vsyncBtn.classList.toggle("active", vsyncOn);
      vsyncBtn.textContent = I18N[lang][vsyncOn ? "l_vsync_on" : "l_vsync_off"];
    });
  }

  const audioBtn = document.getElementById("mock-audio-btn");
  if (audioBtn) {
    audioBtn.addEventListener("click", () => {
      audioOn = !audioOn;
      audioBtn.classList.toggle("active", audioOn);
      audioBtn.textContent = I18N[lang][audioOn ? "l_audio_on" : "l_audio_off"];
    });
  }

  // Simulated Resource Extraction
  const extractBtn = document.getElementById("mock-extract-btn");
  const extractBar = document.getElementById("mock-extract-bar");
  const extractText = document.getElementById("mock-extract-text");
  let extracting = false;
  if (extractBtn && extractBar && extractText) {
    extractBtn.addEventListener("click", () => {
      if (extracting) return;
      extracting = true;
      let pct = 0;
      extractBar.style.width = "0%";
      const timer = setInterval(() => {
        pct = Math.min(100, pct + 14);
        extractBar.style.width = `${pct}%`;
        extractText.textContent =
          lang === "es" ? `Extrayendo assets/ y data/... ${pct}%` : `Extracting assets/ & data/... ${pct}%`;
        if (pct >= 100) {
          clearInterval(timer);
          extracting = false;
          extractText.textContent = I18N[lang].l_extract_done;
        }
      }, 90);
    });
  }

  // Simulated Launch Feedback
  const launchBtn = document.getElementById("mock-launch-btn");
  const mockStatus = document.getElementById("mock-status");
  if (launchBtn && mockStatus) {
    launchBtn.addEventListener("click", () => {
      document.querySelector('.ltab-btn[data-ltab="play"]')?.click();
      const player = (document.getElementById("mock-user")?.value || "JugadorXtra").trim() || "JugadorXtra";
      const worldName = WORLD_TYPES[lang][worldIdx];
      const rd = RENDER_DISTS[rdIdx];
      mockStatus.textContent =
        lang === "es"
          ? `▶ Iniciando MinecraftXtra (${player} • ${worldName} • ${rd})...`
          : `▶ Launching MinecraftXtra (${player} • ${worldName} • ${rd})...`;
      setTimeout(() => {
        mockStatus.textContent = I18N[lang].l_status_ready;
      }, 2800);
    });
  }

  // Guide Tabs
  document.querySelectorAll(".gtab-btn").forEach((btn) => {
    btn.addEventListener("click", () => {
      document.querySelectorAll(".gtab-btn").forEach((b) => {
        b.classList.remove("active");
        b.setAttribute("aria-selected", "false");
      });
      btn.classList.add("active");
      btn.setAttribute("aria-selected", "true");
      const tab = btn.getAttribute("data-gtab");
      ["controls", "commands", "build"].forEach((id) => {
        const panel = document.getElementById(`gtab-panel-${id}`);
        if (panel) panel.hidden = id !== tab;
      });
    });
  });

  // Command Chips Click-to-Copy
  document.querySelectorAll(".cmd-chip").forEach((chip) => {
    chip.addEventListener("click", async () => {
      const cmd = chip.getAttribute("data-cmd") || "";
      const codeEl = chip.querySelector("code");
      const original = codeEl ? codeEl.textContent : "";
      try {
        await navigator.clipboard.writeText(cmd);
        chip.classList.add("copied");
        if (codeEl) codeEl.textContent = lang === "es" ? "✓ ¡Copiado!" : "✓ Copied!";
        setTimeout(() => {
          chip.classList.remove("copied");
          if (codeEl) codeEl.textContent = original;
        }, 1200);
      } catch (_) {}
    });
  });

  // Copy Code Blocks
  function wireCopyButton(btnId, blockId) {
    const btn = document.getElementById(btnId);
    if (!btn) return;
    btn.addEventListener("click", async () => {
      const code = document.getElementById(blockId)?.textContent || "";
      try {
        await navigator.clipboard.writeText(code);
        btn.textContent = I18N[lang].copied_cmd;
        setTimeout(() => {
          btn.textContent = I18N[lang].copy_cmd;
        }, 2000);
      } catch (_) {}
    });
  }
  wireCopyButton("copy-git-btn", "git-cmd-block");
  wireCopyButton("copy-build-btn", "build-cmd-block");

  // Language Toggle
  const langBtn = document.getElementById("lang-toggle");
  if (langBtn) {
    langBtn.addEventListener("click", () => {
      lang = lang === "es" ? "en" : "es";
      try {
        localStorage.setItem("clauncher_lang", lang);
      } catch (_) {}
      applyTranslations();
    });
  }

  // Mobile Menu Drawer
  const mobileBtn = document.getElementById("mobile-menu-btn");
  const mobileNav = document.getElementById("mobile-nav");
  if (mobileBtn && mobileNav) {
    const closeMenu = () => {
      mobileNav.hidden = true;
      mobileBtn.setAttribute("aria-expanded", "false");
    };
    mobileBtn.addEventListener("click", () => {
      const next = mobileNav.hidden;
      mobileNav.hidden = !next;
      mobileBtn.setAttribute("aria-expanded", String(next));
    });
    mobileNav.querySelectorAll("a").forEach((a) => a.addEventListener("click", closeMenu));
    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape") closeMenu();
    });
  }

  // Scroll Reveal, Active Nav & Back-to-Top
  const revealEls = document.querySelectorAll(".reveal");
  if ("IntersectionObserver" in window) {
    const observer = new IntersectionObserver(
      (entries) => {
        entries.forEach((entry) => {
          if (entry.isIntersecting) {
            entry.target.classList.add("visible");
            observer.unobserve(entry.target);
          }
        });
      },
      { threshold: 0.1 }
    );
    revealEls.forEach((el) => observer.observe(el));
  } else {
    revealEls.forEach((el) => el.classList.add("visible"));
  }

  const backTopBtn = document.getElementById("back-to-top");
  const navLinks = Array.from(document.querySelectorAll(".nav-links a[href^='#']"));
  const sections = navLinks
    .map((a) => document.querySelector(a.getAttribute("href")))
    .filter(Boolean);

  function onScroll() {
    const y = window.scrollY;
    if (backTopBtn) backTopBtn.classList.toggle("show", y > 520);

    let activeId = "";
    for (const sec of sections) {
      if (sec.offsetTop - 130 <= y) activeId = sec.id;
    }
    navLinks.forEach((a) => {
      a.classList.toggle("active", a.getAttribute("href") === `#${activeId}`);
    });
  }
  window.addEventListener("scroll", onScroll, { passive: true });
  onScroll();

  if (backTopBtn) {
    backTopBtn.addEventListener("click", () => {
      window.scrollTo({ top: 0, behavior: "smooth" });
    });
  }

  // Animated Isometric Voxel Canvas Background
  function initVoxelCanvas() {
    const canvas = document.getElementById("voxel-bg");
    if (!canvas) return;
    const ctx = canvas.getContext("2d");
    if (!ctx) return;

    const reduceMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    const PALETTES = [
      { top: "#5ce070", left: "#38a84b", right: "#256e32" }, // Emerald
      { top: "#6cd8fa", left: "#3bc4f2", right: "#1f8eb8" }, // Diamond
      { top: "#be94fb", left: "#a56ef7", right: "#7642c7" }, // Amethyst
      { top: "#7a89a6", left: "#4a556b", right: "#2f3747" }  // Stone
    ];

    const cubes = Array.from({ length: 28 }, (_, i) => ({
      x: ((i * 97 + 13) % 100) / 100,
      y: ((i * 53 + 7) % 100) / 100,
      size: 11 + (i % 4) * 5,
      speed: 0.007 + (i % 5) * 0.0035,
      alpha: 0.1 + (i % 4) * 0.04,
      depth: 0.4 + (i % 3) * 0.35,
      palette: PALETTES[i % PALETTES.length]
    }));

    let mouseX = 0;
    let mouseY = 0;
    if (!reduceMotion) {
      window.addEventListener(
        "mousemove",
        (e) => {
          mouseX = (e.clientX / window.innerWidth - 0.5) * 18;
          mouseY = (e.clientY / window.innerHeight - 0.5) * 12;
        },
        { passive: true }
      );
    }

    function resize() {
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      canvas.width = canvas.clientWidth * dpr;
      canvas.height = canvas.clientHeight * dpr;
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    }
    resize();
    window.addEventListener("resize", resize);

    function drawIsoCube(cx, cy, s, pal, alpha) {
      const w = s;
      const h = s * 0.52;
      ctx.globalAlpha = alpha;

      // Top face
      ctx.fillStyle = pal.top;
      ctx.beginPath();
      ctx.moveTo(cx, cy - h);
      ctx.lineTo(cx + w, cy);
      ctx.lineTo(cx, cy + h);
      ctx.lineTo(cx - w, cy);
      ctx.closePath();
      ctx.fill();

      // Left face
      ctx.fillStyle = pal.left;
      ctx.beginPath();
      ctx.moveTo(cx - w, cy);
      ctx.lineTo(cx, cy + h);
      ctx.lineTo(cx, cy + h + s * 0.9);
      ctx.lineTo(cx - w, cy + s * 0.9);
      ctx.closePath();
      ctx.fill();

      // Right face
      ctx.fillStyle = pal.right;
      ctx.beginPath();
      ctx.moveTo(cx + w, cy);
      ctx.lineTo(cx, cy + h);
      ctx.lineTo(cx, cy + h + s * 0.9);
      ctx.lineTo(cx + w, cy + s * 0.9);
      ctx.closePath();
      ctx.fill();
    }

    let last = performance.now();
    function frame(now) {
      const dt = Math.min((now - last) / 1000, 0.1);
      last = now;
      const w = canvas.clientWidth;
      const h = canvas.clientHeight;
      ctx.clearRect(0, 0, w, h);

      for (const c of cubes) {
        if (!reduceMotion) {
          c.y -= c.speed * dt;
          if (c.y < -0.12) c.y = 1.12;
        }
        const px = Math.round(c.x * w + mouseX * c.depth);
        const py = Math.round(c.y * h + mouseY * c.depth);
        drawIsoCube(px, py, c.size, c.palette, c.alpha);
      }
      ctx.globalAlpha = 1;
      if (!reduceMotion) requestAnimationFrame(frame);
    }
    requestAnimationFrame(frame);
  }

  applyTranslations();
  wireReleases(detectGitHubRepo());
  initVoxelCanvas();
})();
