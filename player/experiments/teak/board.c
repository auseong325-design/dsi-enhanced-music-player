#include <nds.h>
#include "scope.h"
#include "teak_tlf_bin.h"

bool scope_boot(void)
{
    return dspExecuteDefaultTLF(teak_tlf_bin) == DSP_EXEC_OK;
}

void scope_off(void) { dspPowerOff(); }

bool scope_submit(const int16_t *input, uint16_t seq)
{
    uintptr_t ptr=(uintptr_t)input;
    if (ptr < 0x02000000u || ptr > 0x02fff000u || (ptr & 1023) ||
        (REG_DSP_PSTS & (DSP_PSTS_CMD0_UNREAD|DSP_PSTS_CMD1_UNREAD|DSP_PSTS_CMD2_UNREAD)))
        return false;
    DC_FlushRange(input, 2 * FFT_WINDOW * sizeof(*input));
    REG_DSP_CMD2=(uint16_t)(ptr>>16);
    REG_DSP_CMD1=(uint16_t)ptr;
    REG_DSP_CMD0=seq;
    return true;
}

bool scope_reply(uint16_t *value)
{
    if (!(REG_DSP_PSTS & DSP_PSTS_REP0_NEW)) return false;
    *value = REG_DSP_REP0;
    return true;
}

bool scope_read(uint16_t *data)
{
    // One fixed-length reply. Put a bound on every wait in the UI path.
    if (REG_DSP_PSTS & (DSP_PSTS_RD_XFER_BUSY | DSP_PSTS_RD_FIFO_READY)) return false;
    uint16_t control=REG_DSP_PCFG & ~(DSP_PCFG_MEMSEL_MASK|DSP_PCFG_RLEN_MASK|
                                      DSP_PCFG_AUTOINC|DSP_PCFG_RSTART);
    REG_DSP_PADR=FFT_RESULT;
    dspSpinWait();
    REG_DSP_PCFG=control | DSP_PCFG_MEMSEL_DATA | DSP_PCFG_AUTOINC |
                 DSP_PCFG_RLEN_16 | DSP_PCFG_RSTART;
    uint32_t start=cpuGetTiming();
    for (int i=0;i<FFT_REPLY_WORDS;i++)
    {
        dspSpinWait();
        while (!(REG_DSP_PSTS & DSP_PSTS_RD_FIFO_READY))
            if (cpuGetTiming()-start > BUS_CLOCK/1000)
            {
                REG_DSP_PCFG=control;
                return false;
            }
        data[i]=REG_DSP_PDATA;
    }
    REG_DSP_PCFG=control;
    return true;
}
