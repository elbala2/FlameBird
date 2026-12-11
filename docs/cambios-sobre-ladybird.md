# Qué cambia FlameBird respecto a Ladybird

FlameBird sigue a Ladybird (`upstream`, rama `master` de
[LadybirdBrowser/ladybird](https://github.com/LadybirdBrowser/ladybird)) y se actualiza con `git merge`. Los conflictos
solo pueden aparecer en ficheros de Ladybird que FlameBird modifica; los ficheros nuevos no dan conflictos. Esta es la
lista, para saber dónde mirar al actualizar. Para regenerarla:

    git fetch upstream
    git diff --stat $(git merge-base HEAD upstream/master) HEAD

## Interfaz (`UI/`)

Es donde está casi todo, y los mayores riesgos de conflicto están en `TabBar.cpp` y `BrowserWindow.cpp`, que acumulan
miles de líneas de FlameBird dentro de ficheros de Ladybird. Ver [La interfaz de FlameBird](interfaz-flamebird.md).
También cambian `UI/cmake/InstallRules.cmake` y `ResourceFiles.cmake` (instalación y marca) y los iconos de
`UI/Icons/`.

## Fuera de la interfaz

Aunque la idea es no tocar el motor, hay cambios pequeños en estas capas:

- **LibWebView**: `Settings.*` (ajustes de FlameBird), `ViewImplementation.*` y `WebContentClient.*` (volumen de la
  página, avisos para el centro multimedia), `Autocomplete.h`, `NotificationFreedesktopArguments.cpp` (identificador).
- **LibWeb**: `MediaSession/ActiveMediaSessionTracker.cpp` (la tarjeta multimedia puede pedir imagen en imagen del vídeo
  que suena) y `Painting/ChromeMetrics.h` (barras de desplazamiento más finas y superpuestas).
- **Services**: `AudioServer` (volumen por pestaña: `set_playback_group_gain` en `AudioServerControl.ipc`, el mezclador
  y `Tabs`) y `Hub` (`HubServer.ipc`, `ConnectionFromUI`: el mensaje que lleva ese volumen).
- **Base/res**: páginas `about:` (marca y ajustes de Tabs) y `tabler-icons.tsv` (nuevo).
- **Meta**: el nombre del navegador (`LADYBIRD_BROWSER_NAME`, por defecto `FlameBird` en `cmake_options.cmake`), del que
  sale `BROWSER_NAME`; identificador de aplicación `io.github.elbala2.FlameBird`, ficheros de escritorio, empaquetado (RPM,
  AppImage) y opciones de CMake.
- **Tests**: `TestLocationEdit.cpp` (casos nuevos) y `TestNotificationFreedesktopArguments.cpp` (identificador).

Los textos de la interfaz que nombran el navegador usan `BROWSER_NAME`, como en Ladybird: no hay que cambiarlos a mano
y no dan conflictos al actualizar.

Los cambios dentro de ficheros de Ladybird van marcados con comentarios `FlameBird:` (o `AD-HOC:` en LibWeb), así que
`git grep -n "FlameBird"` los encuentra.

## Ramas

- `master`: copia de Ladybird.
- `dev`: integración de FlameBird; las PR van contra ella.
