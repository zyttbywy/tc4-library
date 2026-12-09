#include <stdint.h>
#include <arc_vector.h>

#include "../TC4/Devices/Ppu/ppu_protocol.h"
#include "ppu_model.h"

#define SRC_GPSR0_SR0 (*(volatile uint32_t *)0xF4433460U)
#define PPU_CLOCK_HZ (450000000.0F)

volatile PpuSharedData __attribute__((section(".shared_bss_ppu_tc")))
    g_ppuShared;


static void ppu_signal_boot_complete(void)
{
    while ((SRC_GPSR0_SR0 & 0x01000000U) != 0U)
    {
    }

    SRC_GPSR0_SR0 |= 0x04000000U;
}

static inline void ppu_cycle_counter_init(void)
{
    _sr(0xFFFFFFFFU, 0x23);
}

static inline uint32_t ppu_cycle_counter_read(void)
{
    return _lr(0x21);
}

static inline void ppu_memory_barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static volatile PpuInputSlot *ppu_take_ready_slot(void)
{
    volatile PpuInputSlot *selected = (volatile PpuInputSlot *)0;
    uint32_t selectedIndex = 0U;
    uint32_t selectedSequence = UINT32_MAX;
    uint32_t index;

    for (index = 0U; index < PPU_INPUT_SLOT_COUNT; index++)
    {
        if ((g_ppuShared.slots[index].state == PPU_SLOT_READY) &&
            ((selected == 0) || ((int32_t)(g_ppuShared.slots[index].sequence - selectedSequence) < 0)))
        {
            selected = &g_ppuShared.slots[index];
            selectedIndex = index;
            selectedSequence = g_ppuShared.slots[index].sequence;
        }
    }

    if (selected != (volatile PpuInputSlot *)0)
    {
        selected->state = PPU_SLOT_BUSY;
        g_ppuShared.activeSlot = selectedIndex;
        ppu_memory_barrier();
    }

    return selected;
}

int main(void)
{
    _sr(0, 0x409);
    g_ppuShared.modelContract = PPU_MODEL_CONTRACT;
    g_ppuShared.magic = PPU_SHARED_MAGIC;
    g_ppuShared.minCycles = UINT32_MAX;
    g_ppuShared.activeSlot = PPU_NO_ACTIVE_SLOT;
    g_ppuShared.slots[0].state = PPU_SLOT_EMPTY;
    g_ppuShared.slots[1].state = PPU_SLOT_EMPTY;
    ppu_cycle_counter_init();
    ppu_memory_barrier();
    ppu_signal_boot_complete();

    while (1)
    {
        volatile PpuInputSlot *slot = ppu_take_ready_slot();

        if (slot != (volatile PpuInputSlot *)0)
        {
            uint32_t sequence = slot->sequence;
            uint32_t startCycles = ppu_cycle_counter_read();
            uint32_t elapsedCycles;
            PpuModelResult result;
            PpuDetectionBox boxes[PPU_MAX_DETECTIONS];
            uint32_t count;
            uint32_t index;

            ppu_model_run((const uint8_t *)slot->input);
            elapsedCycles = ppu_cycle_counter_read() - startCycles;

            g_ppuShared.lastCycles = elapsedCycles;
            if (elapsedCycles < g_ppuShared.minCycles)
            {
                g_ppuShared.minCycles = elapsedCycles;
            }
            if (elapsedCycles > g_ppuShared.maxCycles)
            {
                g_ppuShared.maxCycles = elapsedCycles;
            }
            g_ppuShared.inferenceMs =
                ((float)elapsedCycles * 1000.0F) / PPU_CLOCK_HZ;
            g_ppuShared.fps = elapsedCycles != 0U ?
                PPU_CLOCK_HZ / (float)elapsedCycles : 0.0F;
            count = ppu_model_read_result(&result, boxes);
            g_ppuShared.outputChecksum = result.outputSample;

            g_ppuShared.resultGeneration++;
            ppu_memory_barrier();
            g_ppuShared.resultClass = result.classIndex;
            g_ppuShared.resultScoreQ15 = result.scoreQ15;
            g_ppuShared.resultMargin = result.margin;
            g_ppuShared.resultCount = count;
#if PPU_MODEL_TASK == PPU_TASK_DETECTION
            for (index = 0U; index < count; ++index) g_ppuShared.boxes[index] = boxes[index];
#else
            (void)sizeof(index);
#endif
            g_ppuShared.runCount++;
            g_ppuShared.heartbeat++;

            ppu_memory_barrier();
            g_ppuShared.resultSequence = sequence;
            ppu_memory_barrier();
            g_ppuShared.resultGeneration++;
            ppu_memory_barrier();
            slot->state = PPU_SLOT_EMPTY;
            g_ppuShared.activeSlot = PPU_NO_ACTIVE_SLOT;
            ppu_memory_barrier();
        }
    }

    return 0;
}
