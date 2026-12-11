# La interfaz de FlameBird

Casi todo FlameBird vive en `UI/Qt/FlameBird/`, separado de los ficheros de Ladybird para que al traer cambios de
Ladybird (`git merge upstream/master`) apenas haya conflictos. Las funciones, vistas por el usuario, están en
[Documentation/FlameBird.md](../Documentation/FlameBird.md); aquí se explica cómo están hechas.

## Cómo se separa de Ladybird

- **Ficheros propios**: todo el código de FlameBird está en `UI/Qt/FlameBird/`. Sus fuentes se listan en
  `UI/Qt/FlameBird/Sources.cmake`, que `UI/Qt/CMakeLists.txt` incluye con una sola línea.
- **Métodos de clases de Ladybird**: las funciones que FlameBird añade a `TabWidget`, `TabBar`, `BrowserWindow`, `Tab`,
  `BookmarksBar` o `Application` se definen en los ficheros de `UI/Qt/FlameBird/` (por ejemplo,
  `TabWidgetSpaces.cpp` define métodos de `TabWidget`). En la cabecera de Ladybird, sus declaraciones y miembros están
  en un único bloque al principio de la clase, entre `// FlameBird: …` y `// End of FlameBird.`
- **Ganchos**: dentro de las funciones de Ladybird solo quedan llamadas cortas a esos métodos, marcadas con
  `// FlameBird` (por ejemplo `initialize_split_view(); // FlameBird` en el constructor de `TabWidget`), y los cambios
  pequeños que no se pueden separar de la lógica de Ladybird (el dibujo de los Essentials, por ejemplo).
- **Puentes**: lo que el código de FlameBird necesita de lo privado de un fichero de Ladybird (constantes y funciones
  `static`) se expone en un bloque al final de ese fichero, declarado en una cabecera `…Internals.h`
  (`TabBarInternals.h`, `BookmarksBarInternals.h`). El código de la barra de herramientas que usa sus clases privadas
  (`WindowToolbarSidebar.inc`) se incluye al final de `WindowToolbar.cpp`.

`git grep -n "FlameBird" -- UI/Qt ':!UI/Qt/FlameBird'` muestra todo lo que queda dentro de ficheros de Ladybird.

## Piezas propias (`UI/Qt/FlameBird/`)

| Fichero | Función |
|---|---|
| `SpaceStore.*` | Modelo de los espacios (`Space`, `SavedSpaceTab`): nombre, icono, colores, carpeta de marcadores y pestañas aparcadas. Se guarda en `Spaces.json`. |
| `SpaceTheme.h` | Colores de un espacio (`#RRGGBBAA`), el degradado del lateral y el color de los separadores según el fondo. |
| `SpaceIcons.*` | Iconos de los espacios: un icono Tabler (`tabler:<nombre>`, catálogo en `Base/res/ladybird/tabler-icons.tsv`), un emoji o letras. |
| `SpaceEditor.*` | Diálogo para crear o editar un espacio (nombre, icono, colores). |
| `SpaceColorPicker.*` | Panel flotante con la rueda de color del espacio: hasta tres puntos de degradado, intensidad y combinaciones predefinidas. |
| `EssentialsStore.*` | La página con la que se fijó cada Essential, para volver a ella. Se guarda en `Essentials.json`. |
| `CommandBar.*` | La barra de comandos en el centro de la página: direcciones, búsquedas (varios motores con sugerencias), pestañas abiertas, marcadores e historial. |
| `CustomizeSidebar.*` | Panel «Customize Sidebar…»: posición de las pestañas, qué muestra el lateral, cuadrícula de Essentials y botones. |
| `SidebarButtons.h` | Catálogo de botones que pueden ir en la fila superior y en el pie del lateral, y su lectura desde los ajustes. |
| `MediaCard.*` | La tarjeta multimedia del lateral: vista previa, controles de Media Session, progreso, volumen de la pestaña e imagen en imagen dentro de la tarjeta. |
| `SidebarFolders.h`, `TabBarSidebarFolders.cpp` | Las carpetas del espacio en el lateral (`SidebarFolders`), dibujadas como pestañas, con arrastre y menú. |
| `TabBarEssentials.cpp` | Cuadrícula configurable de Essentials y las pestañas que se muestran en su carpeta en vez de en la tira. |
| `TabBarContextMenu.cpp` | El menú de una pestaña con «dividir vista» y «fijar al espacio». |
| `TabWidgetSpaces.cpp` | Selector de espacios, botón del espacio con pestañas arriba, animación al cambiar de espacio, fila superior y secciones del lateral, tinte del espacio. |
| `TabWidgetSplitView.cpp` | Vista dividida (`SplitGroup`, divisor `SplitHandle`). Una pestaña arrastrada sobre una mitad de la página se divide con la que estaba seleccionada antes (`SplitDropPreview`). |
| `TabWidgetAutoHide.cpp` | Lateral y barra que se ocultan solos y flotan sobre la página. |
| `TabWidgetMediaCenter.cpp`, `SidebarPipFrame.h` | Centro multimedia del lateral e imagen en imagen dentro de él. |
| `SidebarPictureInPicture.*` | `SidebarPictureInPicture`: la imagen en imagen dentro del lateral. |
| `SidebarMetrics.h` | Medidas propias del lateral (separaciones, ocultado automático). |
| `BrowserWindowSpaces.cpp` | Cambio de espacio (`switch_to_space`), crear/editar/borrar espacios, sincronización de Essentials con marcadores (`sync_essentials`), fijar pestañas al espacio. |
| `BrowserWindowSidebarFolders.cpp` | Pestañas archivadas en carpetas y aparcado de pestañas vivas. |
| `BrowserWindowSidebar.cpp` | Botones y menú del lateral, barra de comandos, «Customize Sidebar…». |
| `BrowserWindowPopupBar.cpp` | Barra mínima de las ventanas emergentes. |
| `WindowToolbarSidebar.inc` | Botones de la fila superior y del pie del lateral, y selectores de espacio. |
| `BookmarksBarSidebar.cpp` | La barra de marcadores del lateral, con las carpetas del espacio. |
| `TabPinnedUrl.cpp` | Página con la que se fijó una Essential («Volver a la página fijada»). |
| `ApplicationSpacesAndMedia.cpp` | Avisos a las ventanas cuando cambian los espacios o lo que suena. |

## Cambios que quedan en ficheros de Ladybird

| Fichero | Qué queda |
|---|---|
| `TabBar.*` | Dibujo y geometría de los Essentials y las carpetas dentro de la tira, y llamadas a los métodos de FlameBird. |
| `BrowserWindow.*` | Llamadas a los métodos de FlameBird (espacios, Essentials, barra de ventanas emergentes). |
| `Application.*` | Crea `SpaceStore` y `EssentialsStore` en la carpeta del perfil, y da a cada espacio su carpeta de marcadores; elige vídeo en el lateral o ventana para la imagen en imagen. |
| `Tab.*` | Enlaces con su Essential (`essential_id`) y su carpeta (`folder_entry_id`), navegación desde la barra de comandos. |
| `WindowToolbar.*`, `LocationEdit.*` | Barra de direcciones con el tema del espacio, que se desliza con él y se oculta sola. |
| `BookmarkStore.*` | Colores de las carpetas y el id del marcador creado. |
| `WebContentView.*`, `RemoteView.h` | Recorte de la página bajo la barra flotante (`set_toolbar_overlay_height`) y volumen de la pestaña (`set_page_volume`, que se envía a Hub). |
| `ChromeStyle.cpp`, `Icon.cpp` | Estilo del lateral. |

## Datos que guarda

En la carpeta de configuración del perfil (en Linux, `~/.config/Ladybird`; el nombre interno sigue siendo Ladybird para
no mover perfiles):

- `Spaces.json`: espacios y sus pestañas aparcadas (`SpaceStore`).
- `Essentials.json`: página de origen de cada Essential (`EssentialsStore`).
- `Bookmarks.json`: marcadores de Ladybird. Cada espacio tiene su propia carpeta en el nivel superior, también el primero: los marcadores que antes se guardaban ahí se pasan a su carpeta la primera vez.
- Los ajustes del navegador (`LibWebView/Settings`), con las claves nuevas de FlameBird.

## Ajustes nuevos

Están en `Libraries/LibWebView/Settings.h` (`TabSettings`), se leen y escriben en
`Libraries/LibWebView/FlameBird/TabSettings.cpp` y se editan en `about:settings` → Tabs
(`Base/res/ladybird/about-pages/settings/tabs.js`) o desde «Customize Sidebar…»:

- `autohide_sidebar`, `autohide_toolbar`: lateral y barra que se ocultan solos.
- `show_essentials_as_icons`, `show_sidebar_folders`, `show_space_switcher`, `show_sidebar_new_tab_button`: qué
  muestra el lateral.
- `sidebar_top_buttons`, `sidebar_buttons`: botones de la fila superior y del pie (ids separados por comas, ver
  `SidebarButtons.h`). Con todo en el lateral, los botones de la ventana (`window-controls`) solo se ven si están en
  una de las dos filas; por defecto van al final de la fila superior.
- `essentials_max_columns`, `essentials_fill_width`, `essentials_centered`, `essentials_tile_height`: cuadrícula de
  Essentials.
- `command_bar_search_engines`: motores con los que busca la barra de comandos, en orden. Las etiquetas de los motores
  se arrastran para cambiarlo.

## Pruebas

`Tests/UI/Qt/TestLocationEdit.cpp` incluye casos de FlameBird. El resto de piezas propias no tiene pruebas
automáticas todavía.
