#pragma once
// Los logros en el HUD (ver nnsdk/logros.h), en tres piezas, todas con el aspecto del menú del juego:
//  - Un botón táctil «LOGROS» debajo de la pestaña SISTEMA, solo con el menú de pausa abierto (main+0x139c164 == 1).
//  - La pantalla de logros, a pantalla completa: los 47 con su icono y su título en el idioma de los textos del juego,
//    la fecha de los conseguidos y «????» en los que no (un toque enseña el título: puede destripar la historia).
//    Se desliza con el dedo o la cruceta; B, Atrás o el botón «ATRÁS» de abajo la cierran. Mientras está abierta el juego
//    no recibe el mando (NnsdkInput::hud_captures), y no lo vuelve a recibir hasta que se sueltan todos los botones.
//  - El aviso de logro conseguido: una tarjeta con su icono y su título que baja desde arriba durante 5 s.
// Títulos e iconos salen de la copia del juego (nnsdk/logros_datos.h); los dibuja un hilo propio (texto con el Canvas de
// Android, que trae todas las letras) y el hilo que presenta solo copia los píxeles ya hechos.
// Las coordenadas son las de la imagen del juego (1920x1080), que se estira a toda la pantalla.

#include <cstdint>

#include "nnsdk/nvn/vk.h"

namespace nvn::hud_logros {

// Un toque (como el Touch de hud.cpp). Devuelve true si es de los logros: el panel de ajustes no debe verlo.
bool touch(uint32_t serial, uint32_t state, int sx, int sy, int x, int y, VkExtent2D extent);
// ¿La pantalla de logros está abierta? (el gesto del panel no hace nada mientras tanto)
bool modal();
// Una vez por frame presentado (reales y generados de LSFG, desde el mismo hilo), encima de la imagen (en
// TRANSFER_DST_OPTIMAL). bgra: 0 RGBA, 1 BGRA, -1 otro formato (no se dibuja). panel_open: el panel de ajustes está fuera.
// done: el fence que señalará el envío de cmd; un buffer no se rellena de nuevo hasta que todos los que lo usaron lo estén.
// Pone barreras de transferencia antes de su primera copia, entre las suyas y detrás de la última.
void record(VkCommandBuffer cmd, VkImage image, VkExtent2D extent, int bgra, int64_t now_ns, bool panel_open, VkFence done);

}  // namespace nvn::hud_logros
