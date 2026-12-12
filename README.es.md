# obs-autoreframe

*[Read in English](README.md)*

Reencuadre automático para [OBS Studio](https://obsproject.com). Añade el filtro **Reencuadre automático** a cualquier fuente de vídeo (una webcam, una capturadora o un archivo multimedia) y seguirá las caras o a las personas del plano con un desplazamiento y un zoom digitales suaves, como haría un operador de cámara.

| Lo que ve el plugin | Lo que ve tu público (16:9) |
|---|---|
| ![Vista de análisis: cada cara lleva un número y el recuadro azul es la ventana de recorte](docs/images/analysis-view.jpg) | ![Resultado: el recorte 16:9 que mantiene a las siete personas en el plano](docs/images/result-16x9.jpg) |

![Siguiendo a la persona 3 con salida vertical 9:16: vista de análisis a la izquierda y resultado a la derecha](docs/images/follow-vertical.jpg)

*Arriba: "Seguir a" en Persona 3 con salida 9:16. La persona elegida aparece en rojo, las demás en amarillo, y el recuadro azul es la ventana de recorte. Foto: NASA, dominio público (consulta los [créditos de las imágenes](#créditos-de-las-imágenes)).*

- **Caras o cuerpo completo**: YuNet para caras y YOLOX-Nano para personas. También puede seguir caras y pasar a cuerpos cuando no se ve ninguna cara.
- **Elige a quién seguir**: escoge a una persona de una lista numerada en las propiedades del filtro y el filtro la seguirá aunque salga del plano un momento. O deja que decida él: encuadrar a todos, seguir a la persona más grande o a la más centrada.
- **Estilos de movimiento**: un solo menú decide cómo se mueve la cámara: Cinematográfico, Suave, Ágil, Rápido o Robótico. Cada estilo es una curva de velocidad (muelle amortiguado, aceleración y frenada suaves, arranque rápido con frenada suave, o lineal) con sus tiempos y zona muerta, y ninguno rebota. Elige Personalizado para ajustarlo todo a mano. Si no queda nadie, el encuadre se mantiene un momento y después vuelve al plano general.
- **Cualquier relación de aspecto**: la de la fuente, 16:9, 9:16 (vertical), 1:1, 4:3, 4:5 o 21:9.
- **Consumo reducido**: la detección se ejecuta en un hilo aparte con la frecuencia que elijas (10 fps por defecto). En una CPU moderna cada detección tarda unos 15 ms. Puedes usar la GPU con CoreML (macOS) o DirectML (Windows).
- **Atajos de teclado**: activar o desactivar el reencuadre, fijar un sujeto, liberarlo y cambiar de estilo de movimiento.
- **Mira lo que ve el plugin**: la vista previa del filtro puede mostrar el plano completo con las detecciones y la ventana de recorte. Tu público nunca ve esta vista de análisis: mientras emites, grabas o usas la cámara virtual o el búfer de repetición, el filtro siempre envía el resultado limpio.

Windows, macOS y Linux; OBS Studio 30 o posterior.

## Instalación

Descarga el paquete de tu plataforma en [Releases](../../releases):

| Plataforma | Paquete |
|---|---|
| Windows | Descomprime en `C:\ProgramData\obs-studio\plugins\` |
| macOS | Ejecuta el instalador `.pkg` (macOS 13.4 o posterior) |
| Ubuntu / Debian | `sudo apt install ./obs-autoreframe-*.deb` |

Reinicia OBS, haz clic derecho sobre una fuente, abre **Filtros** y añade **Reencuadre automático** en *Filtros de efectos*.

## Ajustes

| Ajuste | Qué hace |
|---|---|
| Seguir a | *Todos* usa el modo de *Con varios sujetos*. O elige *Persona N (izquierda / centro / derecha)*: los números coinciden con los de la vista de análisis. Si la persona sale un momento y vuelve cerca, se la retoma. *Actualizar lista* refresca las personas a la vista. |
| Vista previa | *Lo que ve el plugin* (plano completo, detecciones y ventana de recorte), *Resultado con detecciones* o *Solo el resultado*. Mientras OBS está en directo, las vistas de análisis se sustituyen por el resultado. |
| Estilo de movimiento | Cinematográfico, Suave (por defecto), Ágil, Rápido, Robótico o Personalizado. Consulta [Estilos de movimiento](#estilos-de-movimiento). |
| Seguir | Caras, personas (cuerpo completo), o caras y, si no hay, personas |
| Con varios sujetos | Encuadrar a todos / seguir al más grande / seguir al más centrado |
| Relación de aspecto de salida | Forma de la salida del filtro. Se usa la mayor ventana de esa forma que cabe en la fuente. |
| Zoom automático | Hace zoom para que el sujeto ocupe la parte indicada de la altura del plano. Si se desactiva, se usa un zoom fijo. |
| Altura de la cara / persona | Lo cerrado que es el encuadre |
| Zoom máximo | Límite del zoom digital (más zoom implica menos nitidez) |
| Posición vertical de la cara | Aire sobre la cabeza: dónde queda la cara en el plano, medido desde arriba |
| Curva de velocidad | Solo en el estilo *Personalizado*. Natural (muelle amortiguado), aceleración y frenada suaves, arranque rápido con frenada suave, o lineal (velocidad constante). |
| Duración del desplazamiento / zoom | Solo en el estilo *Personalizado*. Lo que tarda aproximadamente un movimiento, en segundos. |
| Zona muerta | Solo en el estilo *Personalizado*. Los movimientos más pequeños que esta parte del plano no mueven la cámara. |
| Mantener encuadre tras perder al sujeto | Cuánto esperar antes de volver al plano general |
| Frecuencia de detección | Detecciones por segundo; con más reacciona antes, pero usa más CPU |
| Dispositivo de inferencia | CPU (por defecto), o GPU mediante CoreML o DirectML |

### Estilos de movimiento

![Posición a lo largo del tiempo para cada estilo de movimiento durante un paneo de un cuarto del plano](docs/images/motion-styles-es.png)

| Estilo | Curva de velocidad | Paneo de un cuarto del plano | Carácter |
|---|---|---|---|
| Cinematográfico | Aceleración y frenada suaves | unos 2,2 s | Lento y suave, zona muerta amplia |
| Suave (por defecto) | Muelle amortiguado | unos 1,4 s | Natural |
| Ágil | Muelle amortiguado | unos 0,7 s | Reacciona antes |
| Rápido / deportes | Arranque rápido, frenada suave | unos 0,5 s | Sigue de cerca la acción, zona muerta pequeña |
| Robótico | Lineal | unos 1,2 s | Velocidad constante, como una cabeza motorizada |

Con las curvas de aceleración y frenada suaves y lineal la velocidad está limitada, así que un movimiento más largo tarda más. El primer zoom desde el plano general tarda unos 4 s con Cinematográfico y unos 3 s con Robótico.

Cada estilo tiene su atajo de teclado. Configúralos en **Ajustes → Atajos**, en la sección de la fuente que lleva el filtro.

## Compilar desde el código fuente

El proyecto usa el sistema de compilación oficial de [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). ONNX Runtime se descarga automáticamente al configurar.

```sh
# macOS (requiere Xcode 16+)
cmake --preset macos && cmake --build --preset macos

# Windows (Visual Studio 2022)
cmake --preset windows-x64 && cmake --build --preset windows-x64

# Ubuntu 24.04
cmake --preset ubuntu-x86_64 && cmake --build --preset ubuntu-x86_64
```

En macOS sin Xcode, `tools/macos-dev.sh install` compila el plugin con las Command Line Tools contra el OBS.app instalado y lo copia en tu carpeta de plugins de usuario (cierra OBS antes). Las versiones publicadas se siguen compilando con los presets de arriba.

### Pruebas

El código de detección, seguimiento y encuadre (`src/core`) no depende de OBS y tiene su propio proyecto de pruebas:

```sh
cmake -S tests -B build_tests -DCMAKE_BUILD_TYPE=Release
cmake --build build_tests --config Release
ctest --test-dir build_tests -C Release --output-on-failure

# Ejecutar los modelos sobre una imagen (PPM binario)
./build_tests/detect_cli foto.ppm
```

## Cómo funciona

1. Cada *1 / frecuencia de detección* segundos, el filtro renderiza la fuente en una textura pequeña (640 px en el lado mayor) y la copia a la CPU un fotograma después, para no bloquear nunca la GPU.
2. Un hilo de trabajo ejecuta los modelos ONNX (letterbox → inferencia → decodificación → NMS).
3. Un seguidor ligero basado en IoU mantiene un ID estable para cada sujeto entre detecciones.
4. El encuadrador elige los sujetos que hay que encuadrar, calcula la ventana de recorte ideal, aplica la zona muerta y mueve la ventana hacia ella en cada fotograma siguiendo la curva de velocidad elegida.
5. Un shader muestrea esa ventana con filtrado bilineal y la dibuja al tamaño de salida.

## Hoja de ruta

- v0.2: control de cámaras PTZ (VISCA over IP y VISCA por puerto serie) que usa el mismo seguimiento para mover una cámara real.

## Créditos de las imágenes

Las imágenes de referencia muestran el plugin sobre *Expedition 64 inflight crew portrait*, de la NASA (dominio público), vía [Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Expedition_64_inflight_crew_portrait_(2).jpg). Su uso aquí no implica ningún respaldo de la NASA.

## Licencia

GPL-2.0 o posterior. Consulta [LICENSE](LICENSE) y [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) para los modelos y bibliotecas incluidos.
