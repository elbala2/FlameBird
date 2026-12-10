# Documentación técnica de FlameBird

FlameBird es un fork de [Ladybird](https://ladybird.org) con una interfaz centrada en el lateral, en la línea de Arc o
Zen: pestañas verticales, Essentials, carpetas, espacios y un centro multimedia. El motor (LibWeb, LibJS) y los
procesos de Ladybird se mantienen casi intactos para poder seguir trayendo los cambios de arriba.

Esta carpeta explica cómo funciona el proyecto por capas y qué hace cada una:

1. [Arquitectura por capas](arquitectura.md): de las bibliotecas base a la interfaz, y cómo viaja una acción del usuario.
2. [La interfaz de FlameBird](interfaz-flamebird.md): las piezas propias de `UI/Qt`, sus datos y sus ajustes.
3. [Qué cambia FlameBird respecto a Ladybird](cambios-sobre-ladybird.md): el mapa de lo tocado fuera de la interfaz,
   para saber dónde pueden aparecer conflictos al actualizar.

Otros documentos:

- [Documentation/FlameBird.md](../Documentation/FlameBird.md): funciones desde el punto de vista del usuario, cómo
  compilar e instalar.
- [Documentation/FlameBirdPlan.md](../Documentation/FlameBirdPlan.md): estado de cada idea y lo pendiente.
- [Documentation/](../Documentation/): la documentación de Ladybird (motor, procesos, estilo de código, pruebas). Es la
  referencia para todo lo que FlameBird no cambia; en especial
  [ProcessArchitecture.md](../Documentation/ProcessArchitecture.md) y
  [LibWebFromLoadingToPainting.md](../Documentation/LibWebFromLoadingToPainting.md).
