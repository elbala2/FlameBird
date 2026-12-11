# FlameBird

FlameBird es un fork de [Ladybird](https://ladybird.org) que cambia solo la interfaz Qt (`UI/Qt`) y algunos ajustes de
`LibWebView`. El motor (LibWeb, LibJS, los servicios) es el de Ladybird sin tocar, así que se puede seguir trayendo el
trabajo de arriba con un `git merge` sin conflictos fuera de la interfaz.

La idea es un navegador centrado en el lateral, en la línea de Arc o Zen: pestañas verticales, Essentials, carpetas,
espacios y un lateral y una barra superior que se esconden para dejar sitio a la página.

El estado de cada idea y lo que falta está en [FlameBirdPlan.md](FlameBirdPlan.md).

## Funciones

### Lateral y barra superior que se ocultan solos

- Ajustes en about:settings → Tabs: «Ocultar el lateral» y «Ocultar la barra de herramientas»
  (`tabs.autohideSidebar`, `tabs.autohideToolbar`).
- Ocultos no ocupan sitio; aparecen flotando sobre la página al llevar el puntero a su borde y se quedan mientras haya un
  menú abierto, un botón pulsado o el foco dentro. Ctrl+L muestra la barra antes de enfocar la dirección.

### Essentials

- Las pestañas fijadas son las Essentials: una cuadrícula de iconos arriba del lateral (o filas, según
  «Personalizar lateral»).
- Cada una es un marcador de la carpeta «Essentials» del espacio. Fijar o desfijar una pestaña, o añadir o borrar un
  marcador en esa carpeta, se refleja en el otro lado.
- Al cerrar una Essential se descarga, pero el icono se queda y vuelve a cargar al elegirla. Si se aleja de la página
  con la que se fijó, sale un punto ámbar y el menú ofrece «Volver a la página fijada».

### Carpetas en el lateral

- Debajo de las pestañas se ven las carpetas de marcadores del espacio actual; el «+» crea una.
- Arrastrar una pestaña a una carpeta la archiva ahí sin cerrarla: sale de la tira, aparece en la carpeta en negrita y
  vuelve al elegirla.

### Espacios

- Cada espacio tiene sus pestañas, sus Essentials, su carpeta de marcadores, un icono y colores de tema.
- Selector redondo al pie del lateral: clic para cambiar, rueda o botones laterales del ratón para pasar al siguiente,
  botón derecho para renombrar, cambiar icono o colores, o borrar. Con las pestañas arriba, el espacio es un botón antes
  de ellas.
- Al cambiar, las pestañas del espacio que se deja siguen vivas (aparcadas). El lateral, la barra de direcciones y la
  de marcadores se deslizan juntos hacia el nuevo espacio.
- Colores del espacio: un panel flotante con una rueda de color. Cada punto es un color del degradado (hasta tres): se
  arrastran para cambiarlos, un clic en la rueda añade uno y un doble clic lo quita. Debajo, la intensidad del tinte,
  combinaciones predefinidas y «None» para volver a los colores del navegador. Los cambios se ven al momento; Escape
  los deshace (`SpaceColorPicker`).

### Barra de comandos

- La dirección se edita en una caja en el centro de la página. Lo escrito va a una página o una búsqueda, o salta a una
  pestaña abierta, un marcador o una página del historial. Al abrir una pestaña nueva, la caja sale vacía y la pestaña
  solo se crea al elegir algo (`CommandBar`).

### Personalizar lateral

- Panel con dónde van las pestañas y qué muestra el lateral (Essentials como iconos, carpetas, selector de espacios,
  botón de nueva pestaña, lateral a la derecha también con todo en el lateral). Se abre con botón derecho en el lateral
  → «Customize Sidebar…» y aparece en el lado contrario al lateral. Los cambios se aplican al momento.
- «Sidebar buttons» (con todo en el lateral): arriba, el pie del lateral en miniatura; abajo, los botones disponibles
  (descargas, nueva pestaña, marcadores, historial, todas las pestañas, buscar pestañas, reabrir pestaña cerrada, nueva
  ventana, ventana privada, ajustes y personalizar). Se arrastran al pie para añadirlos, dentro del pie para ordenarlos
  y fuera para quitarlos; un clic en uno disponible lo añade al final. Se guarda en `tabs.sidebarButtons`
  (`UI/Qt/FlameBird/SidebarButtons.h`).
- No hay botón de «Send feedback».
- Los separadores del lateral eligen una línea clara u oscura según el color del espacio que tienen debajo.

### Centro multimedia y vídeo en el lateral

- Con las pestañas en el lateral, la imagen en imagen no abre una ventana flotante: el vídeo se queda en el pie del
  lateral, a su proporción, con los mismos controles (volver a la pestaña, cerrar).
- Debajo sale lo que suena ahora (título, artista, carátula) con anterior, reproducir o pausar y siguiente, según lo que
  permita la página (Media Session).
- Y una fila por cada pestaña que suena o está silenciada: clic para ir a ella, y su botón para silenciarla.
- Con las pestañas arriba, la imagen en imagen sigue siendo la ventana flotante de Ladybird.

### Ventanas emergentes sencillas

- Las ventanas que abre una página como popup (inicios de sesión, pagos) no llevan pestañas ni lateral: solo una barra
  con el título, el dominio, «Copiar enlace» y «Abrir como pestaña», que la pasa a la ventana normal.

### Marca

- Nombre visible «FlameBird» en títulos, diálogos y páginas internas, y su propio icono y lanzador. El nombre interno de
  la aplicación sigue siendo «Ladybird» para no mover el perfil (`~/.config/Ladybird`, `~/.local/share/Ladybird`).

## Dónde está cada cosa

- `UI/Qt/FlameBird/`: todo el código de la interfaz de FlameBird, separado de Ladybird. Ver
  [docs/interfaz-flamebird.md](../docs/interfaz-flamebird.md) para qué hace cada fichero y cómo se engancha a los de
  Ladybird.
- `UI/Qt/FlameBird/TabWidget*.cpp`, `TabBar*.cpp`: el lateral, el ocultado automático, las carpetas, los espacios,
  la vista dividida y el centro multimedia.
- `UI/Qt/FlameBird/BrowserWindow*.cpp`: espacios (`switch_to_space`, aparcado de pestañas), sincronización de
  Essentials (`sync_essentials`) y pestañas archivadas en carpetas.
- `UI/Qt/FlameBird/SpaceStore.*`, `SpaceTheme.h`: los espacios y sus colores, en `Spaces.json`.
- `UI/Qt/FlameBird/EssentialsStore.*`: la página con la que se fijó cada Essential, en `Essentials.json`.
- `UI/Qt/FlameBird/CommandBar.*`, `CustomizeSidebar.*`: barra de comandos y panel de personalizar.
- `UI/Qt/FlameBird/SidebarPictureInPicture.*`: la imagen en imagen dentro del lateral.
- `Libraries/LibWebView/Settings.*`, `Libraries/LibWebView/FlameBird/TabSettings.cpp` y `Base/res/ladybird/about-pages/settings/tabs.js`: los ajustes nuevos.

Los archivos de datos (`Spaces.json`, `Essentials.json`, `Bookmarks.json`) van en la carpeta de configuración del
perfil, junto a los ajustes.

## Compilar e instalar

Dependencias en Fedora:

    sudo dnf install autoconf-archive automake ccache cmake curl git glslang libdrm-devel liberation-sans-fonts libglvnd-devel libtool nasm ncurses-devel ninja-build patchelf perl-FindBin perl-IPC-Cmd perl-lib perl-Time-Piece pipewire-devel pulseaudio-libs-devel qt6-qtbase-devel qt6-qtpositioning-devel qt6-qttools-devel qt6-qtwayland-devel tar unzip xcb-util-wm-devel zip zlib-ng-compat-static

Primera vez (configura y descarga vcpkg, tarda bastante):

    ./Meta/ladybird.py run

Después, compilar solo lo que cambia:

    ninja -C Build/release ladybird

Instalar para uso diario (deja el lanzador y el comando `flamebird`):

    cmake --install Build/release --prefix ~/.local/opt/flamebird

Los cambios se ven al cerrar y volver a abrir FlameBird desde el lanzador.

Nota: la carpeta `Build/release` guarda rutas absolutas del sitio donde se configuró. Si se mueve el repositorio, hay
que volver a configurar (`./Meta/ladybird.py run`) o dejar un enlace desde la ruta antigua.

## Trabajo con Git

- `master` es la copia de Ladybird; el trabajo de FlameBird va en ramas propias (`flamebird-ui`).
- Para traer novedades de Ladybird, una vez: `git remote add upstream https://github.com/LadybirdBrowser/ladybird.git`.
  Después: `git fetch upstream && git merge upstream/master` en la rama de FlameBird. Los conflictos, si los hay,
  deberían quedar en `UI/Qt`.
