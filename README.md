# C Launcher — Minecraft C++ Edition (MinecraftXtra)

<p align="center">
  <img src="docs/assets/C_Launcher.png" alt="C Launcher" width="76" />
</p>

<p align="center">
  <strong>Motor voxel nativo en C++20 / OpenGL 4.1</strong> con su lanzador gráfico <strong>C Launcher</strong>, instalador <code>.dmg</code> (macOS), instalador <code>.exe</code> / <code>.zip</code> (Windows), logotipo <strong>C++ EDITION</strong> e importación directa de mundos <strong>Java Edition</strong> y <strong>Bedrock Edition</strong>.
</p>

<p align="center">
  <a href="https://Cristianflor9012-oss.github.io/Launcher-C/"><strong>🌐 Página Web Oficial</strong></a> &bull;
  <a href="https://github.com/Cristianflor9012-oss/Launcher-C/releases/latest"><strong>⬇️ Descargar C Launcher (.dmg / .exe)</strong></a> &bull;
  <a href="#importar-mundos-java-y-bedrock"><strong>🌍 Importar Mundos Java &amp; Bedrock</strong></a>
</p>

> **Aviso legal:** Este repositorio contiene únicamente código fuente original en C++20 y utilidades de empaquetado. **No incluye** ningún archivo con derechos de autor de Mojang Studios / Microsoft (`assets/` o `data/`). Al abrir **C Launcher** por primera vez puedes extraer automáticamente tus recursos desde una instalación legítima local de **Minecraft: Java Edition**.

---

## Capturas Reales

| Menú Principal (`C++ EDITION`) | Overworld en tiempo real |
|---|---|
| ![Menú Principal C++ Edition](docs/assets/screenshots/title.png) | ![Overworld MinecraftXtra](docs/assets/screenshots/overworld.png) |

| The End & Ender Dragon | Importador Java / Bedrock en C Launcher |
|---|---|
| ![The End y Ender Dragon](docs/assets/screenshots/end_dimension.png) | ![C Launcher Importador de Mundos](docs/assets/screenshots/launcher_worlds.png) |

---

## Descarga e instalación rápida (Sin compilar)

Visita la web oficial **[https://Cristianflor9012-oss.github.io/Launcher-C/](https://Cristianflor9012-oss.github.io/Launcher-C/)** o descarga directamente desde **[Releases](https://github.com/Cristianflor9012-oss/Launcher-C/releases/latest)**:

### macOS (`.dmg`)
1. Descarga **`C_Launcher-macOS.dmg`**.
2. Ábrelo y arrastra **`C Launcher.app`** a **Aplicaciones**.
3. Al abrirlo por primera vez (app gratuita sin firma comercial de pago): clic derecho → **Abrir** (o `xattr -cr "/Applications/C Launcher.app"`).
4. Pulsa **Jugar** (detectará y extraerá automáticamente tus recursos desde `~/Library/Application Support/minecraft` si aún no están instalados).

### Windows (`.exe` / `.zip`)
1. Descarga **`C_Launcher-Setup-Windows-x64.exe`** (instalador) o **`C_Launcher-Windows-x64.zip`** (portable).
2. Si Windows SmartScreen muestra aviso, pulsa **Más información → Ejecutar de todas formas**.
3. Abre **`C Launcher.exe`** y pulsa **Jugar** (detecta `%APPDATA%\.minecraft` automáticamente).

---

## Importar mundos Java y Bedrock

Puedes jugar con tus mundos reales de Minecraft directamente dentro de **Minecraft C++ Edition**:

- **Desde C Launcher**: usa los botones **`Importa tu mundo Java`** (carpeta o `.zip`) o **`Importa tu mundo Bedrock`** (carpeta `db/` o `.mcworld`) en la pestaña **Jugar** o **Mundos**.
- **Copia directa en `saves/`**: también puedes arrastrar cualquier carpeta de mundo de **Minecraft Java Edition** dentro de la carpeta `saves/`; el juego la reconocerá automáticamente al abrir **"Un jugador / Singleplayer"**.
- **Qué conserva**:
  - **Java Edition (`.mca` / `.mcr`)**: lee `level.dat` (`WorldGenSettings.seed` / `RandomSeed`), posición/rotación/dimensión del jugador, inventario completo (`Slots 0..35`), armadura (`100..103`), `offhand`, bloques waterlogged, biomas, cofres (`block_entities`) y continúa generando terreno nuevo fuera de los chunks explorados usando la **misma semilla original**.
  - **Bedrock Edition (`LevelDB` + `.mcworld`)**: extractor nativo en C++ (SSTables `.ldb`, WAL `.log`, Snappy/zlib, `~local_player`, SubChunks v1/v8/v9 con capa waterlogged y cofres `0x31`).

---

## Características principales

- **C Launcher nativo (C++20 / GLFW / OpenGL 4.1)**: Extracción ZIP/JAR integrada en C++ (zlib), importador de mundos Java y Bedrock, selector de tipo de mundo, distancia de renderizado, idioma y conexión directa a servidores Java.
- **Renderizado OpenGL 4.1 Core**: Chunks 16×256×16 con culling, iluminación suave (AO), propagación de luz de cielo y bloques entre chunks, agua/lava animadas, bloques **waterlogged** (vallas, escaleras, puertas, losas, algas), color de bioma al romper hojas y shader cósmico paralaje para el **End Portal**.
- **Generación de terreno moderna**: 21 biomas (Badlands con terracota por capas, Dark Forest, Stony Peaks, Sunflower Plains, Frozen Ocean con icebergs), splines y domain warping, cuevas *Lush*, *Dripstone*, *Deep Dark*, geodas de amatista y acuíferos planos.
- **Tres dimensiones completas**: Overworld (aldeas, templos, strongholds, mansiones, monumentos, ciudades antiguas y trial chambers), Nether (fortalezas, bastiones, flora) y The End (Ender Dragon, End Cities, fuente de salida y créditos finales).
- **Supervivencia, Inventario y Crafteo**: Carga de más de 1,800 recetas reales JSON (mesa 3×3, horno, cortapiedras y herrería), libro de recetas interactivo, armadura, escudo y logros (*Advancements*).
- **Audio en tiempo real**: Motor SDL3 + `libvorbisfile` con decodificación en hilo de fondo, 93 pistas de música/discos y más de 5,200 sonidos por dimensión y bioma.
- **Multijugador Java (Experimental) & Mods JSON**: Cliente TCP multiplataforma (POSIX / Winsock2) compatible con protocolos Java (`26.4-snapshot-7`, `1.21.4`, `1.21.1`) y soporte para bloques, ítems y recetas personalizados en `mods/`.

---

## Requisitos para compilar desde código fuente

### macOS (Homebrew)
```bash
brew install cmake ninja pkg-config glfw glm nlohmann-json libpng libvorbis sdl3 python3
```

### Linux (Debian / Ubuntu)
```bash
sudo apt update
sudo apt install build-essential cmake ninja-build pkg-config \
  libgl-dev zlib1g-dev libglfw3-dev libglm-dev nlohmann-json3-dev \
  libpng-dev libvorbis-dev libsdl3-dev python3
```

---

## Compilación y empaquetado local

```bash
# 1. Extraer recursos de tu .minecraft local (opcional si usas C Launcher)
python3 tools/extract_assets.py

# 2. Compilar con CMake + Ninja
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

# 3. Ejecutar launcher o juego
./build/"C Launcher"
./build/MinecraftXtra

# 4. Empaquetar distribuciones autocontenidas
./tools/build_macos_dmg.sh   # macOS (.app + .dmg)
./tools/build_windows.ps1    # Windows (.exe + .zip)
```

Pruebas de humo (*smoke tests*, requieren sesión gráfica y `./resources`):
```bash
./build/"C Launcher" --test
./build/MinecraftXtra --test
```

---

## Controles y comandos

| Tecla / Acción | Función |
|---|---|
| `W A S D` | Moverse (doble `W` o `Ctrl` para correr) |
| `Espacio` | Saltar (doble `Espacio` para volar en Creativo) |
| `Shift` | Agacharse / bajar volando |
| `Clic Izquierdo` | Romper bloque / atacar |
| `Clic Derecho` | Colocar bloque / usar ítem / abrir contenedor |
| `E` | Inventario / Modo Creativo |
| `Q` | Soltar ítem (`Shift+Q` suelta todo el stack) |
| `F` | Intercambiar mano secundaria (*offhand*) |
| `L` | Pantalla de Logros (*Advancements*) |
| `T` / `/` | Chat y comandos |
| `M` / `N` | Explorador de música / Siguiente canción |
| `F3` / `F5` / `F11` | Debug / Cambiar cámara / Pantalla completa |

### Comandos disponibles
- `/help`, `/seed [texto|num]`, `/gamemode survival|creative`, `/tp <x> <y> <z>`
- `/time set day|noon|night|<ticks>`, `/weather clear|rain|thunder`
- `/give <item> [cantidad]`, `/clear`, `/heal`, `/kill`
- `/dim overworld|nether|end`, `/locate <estructura>`, `/spawn <mob>`
- `/advancement grant all|<id>`, `/music next|pause|<nombre>`, `/mods`

---

## Créditos

Creado por **[Cristianflor9012-oss](https://github.com/Cristianflor9012-oss)** (**Pon Studios!**) — Código original en C++20.

Licencia del código fuente: [MIT](LICENSE).
