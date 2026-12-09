# FlameBird: plan de cambios sobre la interfaz Qt de Ladybird

Rama de trabajo: `flamebird-ui`. Todo el trabajo vive en `UI/Qt` y en los ajustes de `LibWebView`.

Ladybird ya trae pestañas verticales, pestañas fijadas en cuadrícula cuando el lateral está abierto, la barra de
herramientas dentro del lateral ("Everything in the sidebar"), expansión al pasar el ratón y un modo imagen en imagen.
FlameBird construye encima de eso.

## 1. Lateral y barra superior que se ocultan solos (hecho)

- Ajustes `tabs.autohideSidebar` y `tabs.autohideToolbar` (`TabSettings::autohide_sidebar/autohide_toolbar`), con
  interruptores en about:settings → Tabs.
- `TabWidget::set_autohide()`: el lateral abierto no reserva sitio (`vertical_tabs_layout_width()` = 0) y se muestra
  flotando sobre la página cuando el puntero toca su borde de la ventana. La barra que va sobre la página
  (`m_toolbar_follows_page_column`) deja su hueco a 0 y aparece flotando al tocar el borde superior.
- Un temporizador de 50 ms (`update_autohide()`) decide cuándo mostrar y ocultar; se mantiene visible mientras hay un
  menú abierto, un botón pulsado o el foco dentro (p. ej. escribiendo en la barra de direcciones).
- Ctrl+L muestra la barra antes de enfocar (`Tab::focus_location_editor`). El atajo de alternar el lateral lo muestra.
- La superficie nativa de la página se recorta bajo la barra flotante con
  `WebContentView::set_toolbar_overlay_height()` (mismo mecanismo que la barra de marcadores flotante).

## 2. Pestañas fijadas como "Essentials" (primera fase implementada)

- Ya existen como cuadrícula de iconos (`TabBar::PinnedRegion`, `pinned_tabs_are_tiles()`).
- Se guarda la URL con la que se fijó cada pestaña en `Essentials.json` y existe la acción "Volver a la página fijada".
- Al cerrar una Essential se descarga su contenido, pero el icono permanece y vuelve a abrirse al seleccionarlo.
- Las Essentials alejadas muestran un marcador ámbar y las tiles siguen siendo solo iconos.

## 2b. Essentials como marcadores (implementado)

- Cada espacio tiene una carpeta de marcadores «Essentials» (`Space::essentials_folder_id`; la del primero en la raíz).
  Cada Essential es un marcador de esa carpeta enlazado a su pestaña fijada (`Tab::essential_id`).
- `BrowserWindow::sync_essentials()` sincroniza en los dos sentidos: fijar crea el marcador, desfijar lo borra, añadir un
  marcador a la carpeta crea la pestaña fijada y borrarlo la desfija. Las fijadas antiguas se migran solas.

## 3. Marcadores como carpetas debajo de las fijadas (primera fase implementada)

- La sidebar expandida muestra una barra vertical alimentada por `BookmarkStore`, con carpetas raíz y submenús anidados.
- El botón `+` crea carpetas directamente desde la sidebar; las acciones de edición y persistencia siguen usando el sistema
  existente de bookmarks.
- Arrastrar una pestaña sobre una carpeta del lateral la archiva: se crea un marcador en la carpeta enlazado a la
  pestaña viva (`Tab::folder_entry_id`, `BrowserWindow::m_folder_tabs`). Mientras no está seleccionada se aparca fuera
  de la tira (`park_tab`) sin cerrarse; en la carpeta sale con un punto y en negrita, y al elegirla vuelve.
- Pendiente: sustituir los submenús por un árbol plegable persistente dentro de la propia sidebar y colocar el bloque
  físicamente dentro de la región de Essentials.

## 4. Espacios (primera versión implementada)

- `SpaceStore` guarda `Spaces.json` (espacios, espacio actual y pestañas guardadas de cada uno). Cada espacio nuevo crea
  su carpeta de marcadores, que es la que muestra el lateral; el primero muestra la raíz sin las carpetas de espacios.
- Selector redondo al pie del lateral: clic cambia, botón derecho renombra/borra, «+» crea, rueda pasa al siguiente.
- Al cambiar, las pestañas (y Essentials) del espacio que se deja se aparcan vivas; tras reiniciar, se recrean diferidas.

## 4b. Diseño original de espacios

- Modelo: `Space { id, name, icon, color, pinned[], tabs[] }`, guardado en `spaces.json` junto a los ajustes.
- Primera versión: al cambiar de espacio se guardan URL/título/fijada de las pestañas actuales y se cierran sin ir a
  "reabrir", y se recrean las del espacio destino como pestañas diferidas (`create_deferred_tab`). Coste: se pierde
  el estado de la página (scroll, formularios) y el audio se para al cambiar.
- Segunda versión: aparcar los `Tab*` vivos (`TabWidget::take_tab`) en un contenedor oculto por espacio, cuidando
  `SessionStore` para que no los dé por cerrados.
- Selector de espacios en el pie del lateral y Ctrl+1..9 / gesto de rueda horizontal.

## 5. Modo simple para pestañas abiertas como popup (implementado)

- Las ventanas `IsPopupWindow::Yes` llevan una barra mínima (`initialize_popup_bar`): título, dominio de solo lectura,
  «Copy Link» y «Open as Tab», que mueve la pestaña a una ventana normal (o abre una) con `move_tab_to_window` y cierra
  el popup.

## 6. Vídeo en el lateral + centro multimedia (implementado)

- Con pestañas verticales, `Application::open_picture_in_picture_window` crea `SidebarPictureInPicture` en vez de la
  ventana flotante: el `WebContentView` del vídeo, con sus controles, va dentro de `SidebarPipFrame` en el pie del
  lateral, a la proporción del vídeo. Sin lateral (o en popups) sigue la ventana de Ladybird.
- `TabWidget::update_media_center()` pinta debajo lo que suena según Media Session (título, artista, carátula,
  anterior/reproducir-pausar/siguiente, enviados con `HubConnection::async_media_session_action`) y una fila por cada
  pestaña que suena o está silenciada (ir a ella, silenciar).
- Se actualiza con `HubConnection::media_session_update` y con `Tab::audio_state_changed`.
- Pendiente: que aparezca solo al salir de la pestaña del vídeo (hoy depende de que la página pida imagen en imagen), y
  si se pasa de lateral a pestañas arriba con el vídeo abierto, el vídeo queda oculto hasta cerrarlo.

## 7. Pendiente

- Capa de componentes Qt al estilo ashes-ui (botones, filas, tarjetas) con más animaciones, para unificar el lateral,
  los popovers y el centro multimedia.
- Árbol plegable persistente para las carpetas del lateral (hoy son submenús).
- Icono definitivo: esperar la aprobación del usuario antes de cambiarlo.

## Compilar

Faltan dependencias del sistema en el escritorio:

    sudo dnf install autoconf-archive automake ccache cmake curl git glslang libdrm-devel liberation-sans-fonts libglvnd-devel libtool nasm ncurses-devel ninja-build patchelf perl-FindBin perl-IPC-Cmd perl-lib perl-Time-Piece pipewire-devel pulseaudio-libs-devel qt6-qtbase-devel qt6-qtpositioning-devel qt6-qttools-devel qt6-qtwayland-devel tar unzip xcb-util-wm-devel zip zlib-ng-compat-static

Después: `./Meta/ladybird.py run` (la primera vez tarda bastante por vcpkg). Más detalles en [FlameBird.md](FlameBird.md).
