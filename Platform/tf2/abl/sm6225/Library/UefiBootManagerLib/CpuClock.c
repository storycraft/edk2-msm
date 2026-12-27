/** @file
  Sets the CPU cores to full speed for the program that the boot manager starts.

  TrustZone gives only the little cluster a step at boot (1516 MHz). The big cluster is turned
  on when its first core starts, and stays at step 0 (300 MHz) until a driver of the system
  changes it. Linux has one, Windows does not. The step register keeps its value until the
  cluster is turned on, so it can be written before.
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>

#include "CpuClock.h"

//
// The same registers as in Linux, drivers/cpufreq/qcom-cpufreq-hw.c
//
#define CPU_CLOCK_LITTLE   0x0F521000
#define CPU_CLOCK_BIG      0x0F523000
#define CPU_CLOCK_ENABLE   0x000
#define CPU_CLOCK_TABLE    0x110
#define CPU_CLOCK_ROW      0x20
#define CPU_CLOCK_STEP     0x920
#define CPU_CLOCK_ROWS     12
#define CPU_CLOCK_XO_KHZ   19200
#define CPU_CLOCK_LOW_KHZ  300000

/**
  Set one cluster to its highest step. A repeated speed ends the table, and steps for a
  single active core (turbo) are not used.

  @param  Base  Registers of the cluster.
**/
STATIC
VOID
CpuClockSetCluster (
  IN UINTN  Base
  )
{
  UINT32  Row;
  UINT32  Khz;
  UINT32  Last;
  UINT32  Index;

  Last = 0;
  for (Index = 0; Index < CPU_CLOCK_ROWS; Index++) {
    Row = MmioRead32 (Base + CPU_CLOCK_TABLE + Index * CPU_CLOCK_ROW);
    Khz = ((Row >> 30) == 0) ? CPU_CLOCK_LOW_KHZ : (Row & 0xFF) * CPU_CLOCK_XO_KHZ;
    if ((((Row >> 16) & 7) == 1) || (Khz <= Last)) {
      break;
    }

    Last = Khz;
  }

  //
  // Less than two steps: the table is not filled
  //
  if (Index >= 2) {
    MmioWrite32 (Base + CPU_CLOCK_STEP, Index - 1);
  }
}

VOID
CpuClockSetTop (
  VOID
  )
{
  //
  // On at boot. The big cluster is still off here, see above.
  //
  if ((MmioRead32 (CPU_CLOCK_LITTLE + CPU_CLOCK_ENABLE) & BIT0) == 0) {
    return;
  }

  CpuClockSetCluster (CPU_CLOCK_LITTLE);
  CpuClockSetCluster (CPU_CLOCK_BIG);
}
