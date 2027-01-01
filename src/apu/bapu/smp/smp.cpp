#ifdef DEBUGGER
#include "../../../snes9x.h"
#include "../../../debug.h"
char tmp[1024];
#endif

#include "../snes/snes.hpp"

#define SMP_CPP
namespace SNES {

#ifdef DEBUGGER
#include "debugger/disassembler.cpp"
#endif

SMP smp;

#include "algorithms.cpp"
#include "core.cpp"
#include "iplrom.cpp"
#include "memory.cpp"
#include "timing.cpp"

static inline int min(int a, int b) { return a < b ? a : b; }

void SMP::enter() {
  if(clock >= 0) return;

  if(idle.period) skip_idle();
  else {
    dsp.catch_up();
    if(idle.watching || (uint16)(regs.pc - idle.last_pc + 24) < 48) watch_idle();
  }
  idle.last_pc = regs.pc;

  while(clock < 0) op_step();
}

// Skips whole passes, so this may be in the middle of one, or even of an opcode.
void SMP::skip_idle() {
  if(timers_counted & idle.timers) {
    dsp.catch_up();
    wake();
    return;
  }

  // The opcodes that start before clock 0 and before the next count
  update_timers();
  int count = 0x7fffffff;
  if(idle.timers & 1) count = timer0.clocks_to_count();
  if(idle.timers & 2) count = min(count, timer1.clocks_to_count());
  if(idle.timers & 4) count = min(count, timer2.clocks_to_count());

  // The last opcode takes up to 12 clocks
  if(count <= 12 - clock) dsp.catch_up();
  const int clocks = min(-clock, count) - 1;

  if(clocks >= idle.period) {
    clock += clocks - clocks % idle.period;
    update_timers();
  }
}

// Runs opcodes until the program is back in the same state, or has done something
// that makes this unlikely. It may take several calls.
void SMP::watch_idle() {
  const int start = clock;

  if(!idle.watching) {
    while(opcode_cycle && clock < 0) op_step();
    if(clock >= 0) return;

    idle.watching = true;
    idle.changed = false;
    idle.opcodes = 0;
    idle.clocks = start - clock;
    idle.timers = idle.blocks = 0;
    idle.pc = regs.pc;
    idle.sp = regs.sp;
    idle.ya = regs.ya;
    idle.x = regs.x;
    idle.p = regs.p;
    timers_counted = 0;
  }

  while(clock < 0) {
    op_step();

    if(idle.changed || ++idle.opcodes > 64) {
      idle.watching = false;
      return;
    }

    if(regs.pc == idle.pc && opcode_cycle == 0 && regs.ya == idle.ya && regs.x == idle.x &&
       regs.sp == idle.sp && (unsigned) regs.p == idle.p) {
      idle.watching = false;
      // The DSP must not write to the RAM of the loop
      if((timers_counted & idle.timers) || (dsp.spc_dsp.echo_blocks() & idle.blocks)) return;
      idle.period = idle.clocks + clock - start;
      skip_idle();
      return;
    }
  }

  idle.clocks += clock - start;
}

void SMP::power() {
  Processor::clock = 0;

  timer0.target = 0;
  timer1.target = 0;
  timer2.target = 0;

  reset();
}

void SMP::reset() {
  for(unsigned n = 0x0000; n <= 0xffff; n++) apuram[n] = 0x00;

  opcode_number = 0;
  opcode_cycle = 0;

  regs.pc = 0xffc0;
  regs.sp = 0xef;
  regs.B.a = 0x00;
  regs.x = 0x00;
  regs.B.y = 0x00;
  regs.p = 0x02;

  //$00f1
  status.iplrom_enable = true;

  //$00f2
  status.dsp_addr = 0x00;

  //$00f8,$00f9
  status.ram00f8 = 0x00;
  status.ram00f9 = 0x00;

  //timers
  timer0.enable = timer1.enable = timer2.enable = false;
  timer0.stage1_ticks = timer1.stage1_ticks = timer2.stage1_ticks = 0;
  timer0.stage2_ticks = timer1.stage2_ticks = timer2.stage2_ticks = 0;
  timer0.stage3_ticks = timer1.stage3_ticks = timer2.stage3_ticks = 0;

  update_dsp_clock();
  clock_changed();
}

SMP::SMP() {
  apuram = new uint8[64 * 1024];
}

SMP::~SMP() {
	delete[] apuram;
}

}
