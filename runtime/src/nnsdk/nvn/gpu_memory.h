#pragma once
// Memoria de dispositivo para las imágenes: bloques grandes repartidos entre muchas texturas. Una
// reserva de Vulkan por textura agotaba el driver del Adreno hacia las 1.100 texturas (vkAllocateMemory
// fallaba con ~300 MB en uso y el driver acababa cayéndose), así que solo las enormes van aparte.

#include "nnsdk/nvn/vk.h"  // define la plataforma antes de vulkan.h

namespace nvn {

struct GpuAllocation {
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize offset = 0, size = 0;
    int block = -1;  // -1: reserva propia (memory es suya)
    uint32_t type = 0;
};

// Reserva para esos requisitos en ese tipo de memoria; false si el driver no da más. Con may_wait, si falta RAM
// espera un poco a que Android la recupere (4 rondas con 3 esperas de 40 ms); sin él, o si hubo un fallo hace menos
// de 2 s, hace una sola ronda y vuelve al momento: un reintento no debe bloquear el hilo de envío. Tras el primer
// fallo se devuelven los bloques vacíos y, si había alguno, se repite esa ronda en el acto (sin esperar).
bool gpu_alloc(const VkMemoryRequirements& req, uint32_t memory_type, GpuAllocation& out, bool may_wait = true);
// Devuelve el rango (o la reserva propia) y deja `a` vacío. counts_as_freed = false para deshacer una reserva que no
// llegó a usarse (falló vkBindImageMemory): no cuenta en gpu_freed_bytes, que es la señal de RAM recuperada.
void gpu_free(GpuAllocation& a, bool counts_as_freed = true);
// Bytes devueltos con gpu_free (de reservas usadas) desde el arranque: si sube mucho, una textura sin memoria puede reintentarse antes.
uint64_t gpu_freed_bytes();
// DEPURACIÓN/perfil: bloques y reservas propias vivas, bytes de los bloques y, si used_bytes, cuántos están ocupados.
void gpu_memory_stats(size_t* blocks, size_t* dedicated, VkDeviceSize* block_bytes, VkDeviceSize* used_bytes = nullptr);

}  // namespace nvn
