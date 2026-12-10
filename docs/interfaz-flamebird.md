# La interfaz de FlameBird

Casi todo FlameBird vive en `UI/Qt`. Parte son ficheros nuevos (sin equivalente en Ladybird) y parte son cambios en
ficheros de Ladybird. Las funciones, vistas por el usuario, están en
[Documentation/FlameBird.md](../Documentation/FlameBird.md); aquí se explica cómo están hechas.

## Piezas propias (ficheros nuevos)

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

## Cambios en piezas de Ladybird

| Fichero | Qué añade FlameBird |
|---|---|
| `TabBar.*` | El grueso: el lateral (`TabWidget`) con ocultado automático, carpetas (`SidebarFolders`), selector de espacios, cuadrícula configurable de Essentials, vista dividida (`SplitGroup`), centro multimedia (`update_media_center`, `SidebarPipFrame`, `MediaCard`). |
| `BrowserWindow.*` | Cambio de espacio (`switch_to_space`) y aparcado de pestañas vivas, sincronización de Essentials con marcadores (`sync_essentials`), pestañas archivadas en carpetas, barra mínima de ventanas emergentes (`initialize_popup_bar`). |
| `Application.*` | Crea `SpaceStore` y `EssentialsStore` en la carpeta del perfil; elige vídeo en el lateral o ventana para la imagen en imagen; guarda el estado de Media Session. |
| `Tab.*` | Página con la que se fijó una Essential (`pinned_url`, «Volver a la página fijada»), enlaces con su Essential (`essential_id`) y su carpeta (`folder_entry_id`), navegación desde la barra de comandos (`navigate_from_command_bar`). |
| `WindowToolbar.*`, `LocationEdit.*` | Barra de direcciones con el tema del espacio, que se desliza con él y se oculta sola. |
| `BookmarkStore.*`, `BookmarksBar.*` | Carpetas por espacio y carpeta «Essentials». |
| `PictureInPictureWindow.*` | `SidebarPictureInPicture`: la imagen en imagen dentro del lateral. |
| `WebContentView.*`, `RemoteView.h` | Recorte de la página bajo la barra flotante (`set_toolbar_overlay_height`) y volumen de la pestaña (`set_page_volume`, que se envía a Hub). |
| `ChromeStyle.cpp`, `Icon.cpp`, popovers varios | Estilo y marca (nombre «FlameBird»). |

## Datos que guarda

En la carpeta de configuración del perfil (en Linux, `~/.config/Ladybird`; el nombre interno sigue siendo Ladybird para
no mover perfiles):

- `Spaces.json`: espacios y sus pestañas aparcadas (`SpaceStore`).
- `Essentials.json`: página de origen de cada Essential (`EssentialsStore`).
- `Bookmarks.json`: marcadores de Ladybird, que FlameBird usa para las carpetas del lateral y las Essentials.
- Los ajustes del navegador (`LibWebView/Settings`), con las claves nuevas de FlameBird.

## Ajustes nuevos

Están en `Libraries/LibWebView/Settings.h` (`TabSettings`) y se editan en `about:settings` → Tabs
(`Base/res/ladybird/about-pages/settings/tabs.js`) o desde «Customize Sidebar…»:

- `autohide_sidebar`, `autohide_toolbar`: lateral y barra que se ocultan solos.
- `show_essentials_as_icons`, `show_sidebar_folders`, `show_space_switcher`, `show_sidebar_new_tab_button`: qué
  muestra el lateral.
- `sidebar_top_buttons`, `sidebar_buttons`: botones de la fila superior y del pie (ids separados por comas, ver
  `SidebarButtons.h`).
- `essentials_max_columns`, `essentials_fill_width`, `essentials_centered`, `essentials_tile_height`: cuadrícula de
  Essentials.
- `command_bar_search_engines`: motores con los que busca la barra de comandos.

## Pruebas

`Tests/UI/Qt/TestLocationEdit.cpp` incluye casos de FlameBird. El resto de piezas propias no tiene pruebas
automáticas todavía.
