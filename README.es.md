# obs-autoreframe

*[Read in English](README.md)*

Reencuadre automático para [OBS Studio](https://obsproject.com). Añade el filtro **Reencuadre automático** a cualquier fuente de vídeo (una webcam, una capturadora o un archivo multimedia) y seguirá las caras o a las personas del plano con un desplazamiento y un zoom digitales suaves, como haría un operador de cámara.

- **Caras o cuerpo completo**: YuNet para caras y YOLOX-Nano para personas. También puede seguir caras y pasar a cuerpos cuando no se ve ninguna cara.
- **Varias personas en el plano**: encuadrar a todos, seguir a la más grande o a la más centrada, o fijar a una persona y seguirla.
- **Movimiento cinematográfico**: una zona muerta ignora los movimientos pequeños, y el suavizado con amortiguamiento crítico evita temblores y rebotes en el desplazamiento y el zoom. Si no queda nadie, el encuadre se mantiene un momento y después vuelve al plano general.
- **Cualquier relación de aspecto**: la de la fuente, 16:9, 9:16 (vertical), 1:1, 4:3, 4:5 o 21:9.
- **Consumo reducido**: la detección se ejecuta en un hilo aparte con la frecuencia que elijas (10 fps por defecto). En una CPU moderna cada detección tarda unos 15 ms. Puedes usar la GPU con CoreML (macOS) o DirectML (Windows).
- **Atajos de teclado**: activar o desactivar el reencuadre, fijar un sujeto y liberarlo.
- **Vistas de depuración**: mostrar las detecciones, o el plano completo con la ventana de recorte dibujada encima.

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
| Seguir | Caras, personas (cuerpo completo), o caras y, si no hay, personas |
| Con varios sujetos | Encuadrar a todos / el más grande / el más centrado / sujeto fijado |
| Fijar el sujeto actual | En modo *fijado*, elige el sujeto que se está siguiendo o el más centrado. Si se pierde un momento, retoma el más cercano. |
| Relación de aspecto de salida | Forma de la salida del filtro. Se usa la mayor ventana de esa forma que cabe en la fuente. |
| Zoom automático | Hace zoom para que el sujeto ocupe la parte indicada de la altura del plano. Si se desactiva, se usa un zoom fijo. |
| Altura de la cara / persona | Lo cerrado que es el encuadre |
| Zoom máximo | Límite del zoom digital (más zoom implica menos nitidez) |
| Posición vertical de la cara | Aire sobre la cabeza: dónde queda la cara en el plano, medido desde arriba |
| Suavizado del desplazamiento / zoom | Lo que tarda aproximadamente un movimiento, en segundos |
| Zona muerta | Los movimientos más pequeños que esta parte del plano no mueven la cámara |
| Mantener encuadre tras perder al sujeto | Cuánto esperar antes de volver al plano general |
| Frecuencia de detección | Detecciones por segundo; con más reacciona antes, pero usa más CPU |
| Dispositivo de inferencia | CPU (por defecto), o GPU mediante CoreML o DirectML |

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
4. El encuadrador elige los sujetos que hay que encuadrar, calcula la ventana de recorte ideal, aplica la zona muerta y mueve la ventana hacia ella en cada fotograma con un suavizado de amortiguamiento crítico.
5. Un shader muestrea esa ventana con filtrado bilineal y la dibuja al tamaño de salida.

## Hoja de ruta

- v0.2: control de cámaras PTZ (VISCA over IP y VISCA por puerto serie) que usa el mismo seguimiento para mover una cámara real.

## Licencia

GPL-2.0 o posterior. Consulta [LICENSE](LICENSE) y [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) para los modelos y bibliotecas incluidos.
