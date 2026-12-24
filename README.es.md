<p align="center"><img src="custom_builder_web/assets/zephtacore-mark.png" alt="" width="76"></p>

# ZephtaCore

**Firmware LoRa abierto para MeshCore y Meshtastic en una sola radio.** Está construido sobre Zephyr y se basa en [ZephCore](https://github.com/liquidraver/ZephCore).

[**Instalar ZephtaCore**](https://xejarque.github.io/ZephtaCore/flasher.html) · [Web del proyecto](https://xejarque.github.io/ZephtaCore/) · [Características](https://xejarque.github.io/ZephtaCore/#caracteristicas) · [Ayuda](https://xejarque.github.io/ZephtaCore/docs/) · [Versiones](https://github.com/xejarque/ZephtaCore/releases) · [English](README.md)

## Beta pública

- **Companion.** Empareja con la app MeshCore. Los canales Meshtastic aparecen junto a los de MeshCore y los mensajes directos Meshtastic compatibles llegan a la misma app.
- **Repetidor.** Retransmite ambas redes y ajusta por separado qué reenvía en cada una. Configura el nodo por USB y consulta su estado desde la consola serie.
- **ThinkNode M1.** Su dashboard de tinta electrónica muestra la actividad de MeshCore y Meshtastic en paralelo.

### Primeros pasos

1. Abre [Instalar](https://xejarque.github.io/ZephtaCore/flasher.html). Selecciona la revisión exacta de la placa y el rol. Para USB serie, usa Chrome o Edge en un ordenador. También puedes descargar el firmware en [Releases](https://github.com/xejarque/ZephtaCore/releases).
2. Sigue la [guía de primeros pasos](https://xejarque.github.io/ZephtaCore/docs/guia-inicio.html) o la [guía del repetidor](https://xejarque.github.io/ZephtaCore/docs/repetidor-solar.html).
3. Abre [Configurar](https://xejarque.github.io/ZephtaCore/builder.html) si quieres preparar los ajustes del nodo. El perfil de radio predeterminado es el de la red de Cataluña (869,618 MHz, ancho de banda de 62,5 kHz, SF7, CR 4/6). Usa los mismos parámetros y ajustes de canal que los dispositivos con los que quieras comunicarte.

Consulta la [guía de migración y copias de seguridad](https://xejarque.github.io/ZephtaCore/docs/guia-inicio.html#datos) antes de cambiar de firmware o rol. Si vienes de Meshtastic en una placa nRF52, elige la instalación limpia.

## Qué añade al firmware original

[MeshCore](https://github.com/meshcore-dev/MeshCore) es el protocolo y el firmware original, hecho con Arduino. [ZephCore](https://github.com/liquidraver/ZephCore) lo reescribe sobre Zephyr. ZephtaCore parte de ZephCore 1.19.1 y conserva la compatibilidad con ambos.

| | MeshCore | ZephCore | ZephtaCore |
|---|---|---|---|
| Red y app MeshCore | Sí | Sí | Sí |
| Sistema base | Arduino | Zephyr | Zephyr |
| Canales Meshtastic en la app MeshCore | No | No | Sí, como `#mt-*` |
| Mensajes directos cifrados con Meshtastic | No | No | Sí, con confirmación |
| Repetidor para las dos redes | No | No | Sí |
| Espera antes de repetir | Fija | Se ajusta sola | Se ajusta sola, en las dos redes |
| Detección de canal ocupado adaptativa | No | Sí | Sí |

Además, frente a ZephCore, ZephtaCore trae:

- **BBS dentro del repetidor.** Tablones, correo, muro, encuestas y partidas, guardados en el nodo y sincronizados con otras BBS al alcance. Viene apagada (`mc.bbs.enable on`). Para Heltec V4.3 y placas con memoria externa, como ThinkNode M1 o Wio Tracker L1.
- **Sala virtual.** Un chat con identidad propia en un repetidor, abierto, de solo lectura o con contraseña.
- **Políticas de reenvío.** Nada, lo esencial o todo en Meshtastic, con límites por red y Zero-Hop entre repetidores fijos.
- **Diagnóstico.** Estadísticas y vecinos por red, trazas Meshtastic y un bot de ping opcional.
- **Copias de seguridad.** Por USB desde el navegador, y una copia de rescate interna. El archivo exportado no va cifrado.

El modo off-grid, la hora por malla, la escucha por ciclos, KISS, MQTT y el soporte de Linux vienen de ZephCore. ZephtaCore solo publica firmware de companion y repetidor; los demás roles hay que compilarlos.

### Límites conocidos

- Las dos redes deben compartir frecuencia, ancho de banda y factor de dispersión.
- Las placas con radio SX127x solo hablan MeshCore.
- En radios LR11x0 puede perderse algún mensaje de nodos MeshCore antiguos con preámbulo corto.
- Con Meshtastic activo, la escucha por ciclos apenas ahorra batería.
- La posición que compartes en Meshtastic sale con precisión completa.

## Hardware

ZephtaCore se ha ejecutado en GAT562, Heltec V3, Heltec V4, Heltec T114, ThinkNode M1, ProMicro y SenseCAP T1000‑E con el preset de la red de Cataluña.

Consulta la [lista de placas](docs/supported_boards.md) para ver los modelos y [el instalador](https://xejarque.github.io/ZephtaCore/flasher.html) para comprobar los binarios disponibles en la beta: hay 37 placas con firmware publicado (21 nRF52840, 12 ESP32, 3 nRF54L y 1 MG24).

## Desarrollo e incidencias

[Reporta un fallo](https://github.com/xejarque/ZephtaCore/issues/new/choose) con la placa, el rol, la versión de firmware y los pasos para reproducirlo. Para informes privados, sigue la [política de seguridad](SECURITY.md).

- [Guía de compilación](docs/BUILDING.md) y [pruebas de host](tests/README.md)
- [Referencia CLI](docs/CLI_commands.md) y [soporte Meshtastic](docs/zephtacore/README.md)
- [Arquitectura](docs/ARCHITECTURE.md), [diseño](docs/DESIGN.md) y [notas de versión](releasenotes/)

## Proyectos relacionados

- [Meshtacore](https://xejarque.github.io/meshtacore-firmware/). Firmware. Parte de Meshtastic y le añade MeshCore en la misma radio, comandos por radio y herramientas para nodos remotos.
- [MeshtaCore para Android](https://xejarque.github.io/nexus-android/). App de móvil. Mensajes, nodos y mapa de las dos redes, con diagnóstico de radio y administración de repetidores.
- [RemoteTerm](https://xejarque.github.io/Remote-Terminal-for-MeshCore/). Servidor web. Deja la radio en casa y úsala desde el navegador. Este fork entiende los dos firmwares.
- [ZephBBS](https://xejarque.github.io/zephbbs-app/). App gráfica para entrar en la BBS por radio: tablones, correo y partidas. Tiene demo en el navegador.
- [zbbs](https://xejarque.github.io/zephbbs-cli/). La misma BBS desde una ventana de terminal.

## Créditos y licencia

ZephtaCore se basa en [ZephCore](https://github.com/liquidraver/ZephCore), [MeshCore](https://github.com/meshcore-dev/MeshCore) y [Zephyr](https://zephyrproject.org/). Gracias a las comunidades de MeshCore y Meshtastic. Consulta [LICENSE](LICENSE) para la licencia MIT y los avisos de código, parches y recursos de terceros.

Meshtastic® es una marca registrada de Meshtastic LLC. ZephtaCore es independiente y no está afiliado a Meshtastic, MeshCore ni ZephCore.
