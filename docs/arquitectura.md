# Arquitectura por capas

FlameBird hereda la arquitectura de Ladybird: un navegador multiproceso escrito en C++ (con algo de Rust), construido con
CMake y dependencias de vcpkg. Las capas, de abajo arriba:

```
 UI/Qt  ─────────────── interfaz (ventanas, lateral, pestañas)   ← aquí vive casi todo FlameBird
   │  LibWebView (ajustes, vista de una página, conexión con Hub)
   │
 Services/  ─────────── procesos: Hub, WebContent, RequestServer, Compositor, AudioServer…
   │
 Libraries/  ────────── bibliotecas: LibWeb, LibJS, LibGfx, LibMedia, LibIPC, LibCore…
   │
 AK/  ───────────────── biblioteca base (contenedores, cadenas, punteros inteligentes)
```

Además: `Base/res/` (recursos: páginas `about:`, iconos, plantillas), `Meta/` (scripts de compilación, CMake,
empaquetado), `Tests/` (pruebas) y `Utilities/` (herramientas de línea de comandos).

## AK

La «biblioteca estándar» del proyecto: `String`, `Vector`, `HashMap`, `Optional`, `ErrorOr`, `RefPtr`/`NonnullRefPtr`,
etc. Todo el código la usa en lugar de la STL. Ver [SmartPointers.md](../Documentation/SmartPointers.md) y
[Patterns.md](../Documentation/Patterns.md).

## Libraries

Cada carpeta `Lib*` es una biblioteca con una responsabilidad:

- **LibWeb**: el motor HTML/CSS/DOM (carga, estilo, maquetación, pintado). **LibJS**: el motor de JavaScript.
  **LibGC**: el recolector de basura de ambos.
- **LibGfx** (gráficos, fuentes, imágenes), **LibMedia**/**LibAudio** (audio y vídeo), **LibHTTP**/**LibRequests**/**LibURL**
  (red), **LibIPC** (mensajes entre procesos, generados a partir de ficheros `.ipc`), **LibCore** (bucle de eventos,
  ficheros, procesos).
- **LibWebView**: el puente entre una interfaz y el motor. Tiene la `ViewImplementation` que muestra una página,
  la conexión con WebContent (`WebContentClient`), el autocompletado y los **ajustes** del navegador
  (`Settings.h/.cpp`), que se editan en `about:settings`.

## Services (procesos)

Ladybird separa el trabajo en procesos para aislar el contenido web. Resumen (detalle en
[ProcessArchitecture.md](../Documentation/ProcessArchitecture.md)):

- **UI** (`ladybird`): la aplicación Qt. Dibuja ventanas y pestañas, muestra los fotogramas y convierte lo que hace el
  usuario en mensajes. No ejecuta páginas.
- **Hub**: lanza y conecta los demás procesos, y guarda el estado compartido (cookies, almacenamiento, permisos).
- **WebContent**: un renderizador. Ejecuta LibWeb y LibJS para un conjunto de documentos, aislado en un sandbox.
- **RequestServer** (red), **ImageDecoder** (imágenes), **Compositor** (rasterizado y presentación en GPU),
  **MediaServer**/**AudioServer**/**VideoDecoderServer** (multimedia), **WebRTCClient**, **CameraServer**.

Los procesos hablan entre sí con los protocolos de los ficheros `*.ipc` (por ejemplo `Services/Hub/HubServer.ipc`),
de los que se generan las clases de conexión.

## UI/Qt

La interfaz de escritorio (Linux y otros) hecha con Qt 6. Sus piezas principales de Ladybird son
`Application` (arranque, ventanas, imagen en imagen), `BrowserWindow` (una ventana), `Tab` (una pestaña con su
`WebContentView`), `TabBar`/`TabWidget` (la tira de pestañas y el lateral), `WindowToolbar` y `LocationEdit` (barra
de direcciones) y `BookmarkStore`/`BookmarksBar` (marcadores). FlameBird añade sus propias piezas encima: ver
[La interfaz de FlameBird](interfaz-flamebird.md).

## Base/res

Recursos que se instalan con el navegador. Las páginas internas (`about:settings`, `about:version`, `about:welcome`,
la página de error) son HTML/JS en `Base/res/ladybird/about-pages/`. FlameBird añade `tabler-icons.tsv`, el catálogo de
iconos Tabler para los espacios.

## Meta y compilación

- `Meta/ladybird.py run` configura (descarga vcpkg la primera vez), compila y lanza. Después basta
  `ninja -C Build/release ladybird`.
- `Meta/CMake/` reúne opciones, empaquetado (`packaging.cmake`, `cpack_project_config.cmake`) y los ficheros de
  escritorio (`freedesktop/`). `Meta/package-appimage.sh` genera una AppImage.
- Instrucciones completas: [Documentation/FlameBird.md](../Documentation/FlameBird.md#compilar-e-instalar) y
  [BuildInstructionsLadybird.md](../Documentation/BuildInstructionsLadybird.md).

## Tests

`Tests/` contiene las pruebas de cada biblioteca y de la interfaz (`Tests/UI/Qt/`), además de las pruebas del motor
(`Tests/LibWeb/`). Ver [Testing.md](../Documentation/Testing.md).

## Cómo viaja una acción: ejemplo

El usuario escribe una dirección en la barra de comandos de FlameBird:

1. **UI/Qt**: `CommandBar` decide si lo escrito es una dirección, una búsqueda, una pestaña abierta o un marcador, y
   le pide a la `Tab` que navegue.
2. **LibWebView**: la `ViewImplementation` de esa pestaña envía la petición por IPC.
3. **Hub** decide qué proceso **WebContent** aloja el documento; ese proceso pide los recursos a **RequestServer**.
4. **WebContent** (LibWeb + LibJS) carga, maqueta y graba la página; el **Compositor** la convierte en píxeles.
5. **UI/Qt** muestra los fotogramas y recibe avisos (título, icono, audio, Media Session) con los que actualiza el
   lateral y el centro multimedia.
