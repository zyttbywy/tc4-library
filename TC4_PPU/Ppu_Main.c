#include <stdint.h>
#include <arc_vector.h>

#include "../TC4/Devices/Ppu/ppu_protocol.h"

#define SRC_GPSR0_SR0 (*(volatile uint32_t *)0xF4433460U)
#define PPU_CLOCK_HZ (450000000.0F)
#define MODEL_OUTPUT_SIZE (8U)

void entry(const uint8_t *tensor_input, float __vccm *tensor_output);

volatile PpuSharedData __attribute__((section(".shared_bss_ppu_tc")))
    g_ppuShared;

static float __vccm g_modelOutput[MODEL_OUTPUT_SIZE];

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

static float ppu_abs_float(float value)
{
    return value < 0.0F ? -value : value;
}

static float ppu_fast_sigmoid(float value)
{
    return 0.5F + (0.5F * value) / (1.0F + ppu_abs_float(value));
}

static float benchmark_output_checksum(void)
{
    uint32_t index;
    float checksum = 0.0F;

    for (index = 0U; index < MODEL_OUTPUT_SIZE; index += 31U)
    {
        checksum += g_modelOutput[index];
    }

    return checksum;
}

static void ppu_decode_classification(void)
{
    uint32_t bestIndex = 0U;
    uint32_t secondIndex = 1U;
    uint32_t index;
    float bestLogit;
    float secondLogit;
    float margin;

    if (g_modelOutput[secondIndex] > g_modelOutput[bestIndex])
    {
        bestIndex = 1U;
        secondIndex = 0U;
    }
    bestLogit = g_modelOutput[bestIndex];
    secondLogit = g_modelOutput[secondIndex];
    for (index = 2U; index < PPU_CARD_CLASS_COUNT; index++)
    {
        float logit = g_modelOutput[index];
        if (logit > bestLogit)
        {
            secondLogit = bestLogit;
            secondIndex = bestIndex;
            bestLogit = logit;
            bestIndex = index;
        }
        else if (logit > secondLogit)
        {
            secondLogit = logit;
            secondIndex = index;
        }
    }
    (void)secondIndex;
    margin = bestLogit - secondLogit;
    g_ppuShared.resultClass = bestIndex;
    g_ppuShared.resultScoreQ15 =
        (uint32_t)(ppu_fast_sigmoid(margin) * 32767.0F + 0.5F);
    g_ppuShared.resultMargin = margin;
    g_ppuShared.resultCount = 1U;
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
            (g_ppuShared.slots[index].sequence < selectedSequence))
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

            entry((const uint8_t *)slot->input, g_modelOutput);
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
            g_ppuShared.fps = PPU_CLOCK_HZ / (float)elapsedCycles;
            g_ppuShared.outputChecksum = benchmark_output_checksum();

            g_ppuShared.resultGeneration++;
            ppu_memory_barrier();
            ppu_decode_classification();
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
