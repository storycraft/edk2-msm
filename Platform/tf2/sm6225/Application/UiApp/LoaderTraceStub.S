//
// Reports crashes of the Windows loader after ExitBootServices.
// The stub runs with VA = PA, so it can turn the MMU off and go on in our code.
//
#include <AsmMacroIoLibV8.h>

.text
.p2align 3
ASM_GLOBAL ASM_PFX(LoaderTraceStub)
ASM_GLOBAL ASM_PFX(LoaderTraceStubEnd)
ASM_PFX(LoaderTraceStub):
  msr   tpidr_el0, x0
  msr   tpidrro_el0, x1
  mrs   x1, sctlr_el1
  bic   x1, x1, #0x1          // MMU off
  bic   x1, x1, #0x4          // data cache off
  ldr   x0, 1f
  dsb   sy
  msr   sctlr_el1, x1
  isb
  ldr   x1, 2f
  br    x0
  nop
1: .quad 0                    // address of LoaderTraceEntry
2: .quad 0                    // number of the vector
ASM_PFX(LoaderTraceStubEnd):

.p2align 3
ASM_GLOBAL ASM_PFX(LoaderTraceEntry)
ASM_PFX(LoaderTraceEntry):
  adrp  x0, ASM_PFX(mTraceRegs)
  add   x0, x0, :lo12:ASM_PFX(mTraceRegs)
  stp   x2, x3, [x0, #16]
  stp   x4, x5, [x0, #32]
  stp   x6, x7, [x0, #48]
  stp   x8, x9, [x0, #64]
  stp   x10, x11, [x0, #80]
  stp   x12, x13, [x0, #96]
  stp   x14, x15, [x0, #112]
  stp   x16, x17, [x0, #128]
  stp   x18, x19, [x0, #144]
  stp   x20, x21, [x0, #160]
  stp   x22, x23, [x0, #176]
  stp   x24, x25, [x0, #192]
  stp   x26, x27, [x0, #208]
  stp   x28, x29, [x0, #224]
  mov   x2, sp
  stp   x30, x2, [x0, #240]
  mrs   x2, tpidr_el0
  mrs   x3, tpidrro_el0
  stp   x2, x3, [x0]
  msr   spsel, #1
  adrp  x2, ASM_PFX(mTraceStack)
  add   x2, x2, :lo12:ASM_PFX(mTraceStack)
  add   x2, x2, #0x2000
  mov   sp, x2
  mov   x0, x1
  bl    ASM_PFX(LoaderTraceReport)
0:
  wfi
  b     0b

//
// VOID LoaderTracePhysicalCopy (UINT32 *To, UINT32 *From, UINTN Words)
// Write over firmware code, which the page tables may protect, with the MMU off.
// Both ranges have to be cleaned from the cache before.
//
.p2align 3
ASM_GLOBAL ASM_PFX(LoaderTracePhysicalCopy)
ASM_PFX(LoaderTracePhysicalCopy):
  mrs   x7, daif
  msr   daifset, #0xf
  mrs   x5, sctlr_el1
  bic   x6, x5, #0x1
  bic   x6, x6, #0x4
  dsb   sy
  msr   sctlr_el1, x6
  isb
0:
  cbz   x2, 1f
  ldr   w4, [x1], #4
  str   w4, [x0], #4
  sub   x2, x2, #1
  b     0b
1:
  dsb   sy
  ic    ialluis
  dsb   sy
  isb
  msr   sctlr_el1, x5
  isb
  msr   daif, x7
  ret

//
// Runtime services for the operating system. The stock drivers need memory and
// hardware that is not there any more, so nothing of them runs after the hand over.
//
.p2align 3
ASM_GLOBAL ASM_PFX(LoaderTraceRuntime)
ASM_GLOBAL ASM_PFX(LoaderTraceRuntimeNotFound)
ASM_GLOBAL ASM_PFX(LoaderTraceRuntimeReset)
ASM_GLOBAL ASM_PFX(LoaderTraceRuntimeEnd)
ASM_PFX(LoaderTraceRuntime):
  mov   x0, #3                  // EFI_UNSUPPORTED
  movk  x0, #0x8000, lsl #48
  ret
ASM_PFX(LoaderTraceRuntimeNotFound):
  mov   x0, #14                 // EFI_NOT_FOUND
  movk  x0, #0x8000, lsl #48
  ret
ASM_PFX(LoaderTraceRuntimeReset):
  cmp   w0, #2                  // EfiResetShutdown
  mov   w0, #0x9                // PSCI SYSTEM_RESET
  mov   w1, #0x8                // PSCI SYSTEM_OFF
  csel  w0, w1, w0, eq
  movk  w0, #0x8400, lsl #16
  smc   #0
0:
  b     0b
ASM_PFX(LoaderTraceRuntimeEnd):
