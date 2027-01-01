void SMP::tick() {
  if(++clock >= timer_clock) update_timers();
}

void SMP::tick(unsigned clocks) {
  clock += clocks;
  if(clock >= timer_clock) update_timers();
}

void SMP::op_io() {
  tick();
}

void SMP::op_io(unsigned clocks) {
  tick(clocks);
}

uint8 SMP::read(uint16 addr) {
  tick();
  if(idle.watching) watch_read(addr);
  if((addr & 0xfff0) == 0x00f0) return mmio_read(addr);
  if(addr >= 0xffc0 && status.iplrom_enable) return iplrom[addr & 0x3f];
  return apuram[addr];
}

void SMP::write(uint16 addr, uint8 data) {
  tick();
  if(idle.watching) watch_write(addr, data);
  if((addr & 0xfff0) == 0x00f0) mmio_write(addr, data);
  apuram[addr] = data;  //all writes go to RAM, even MMIO writes
}

uint8 SMP::readstack()
{
  tick();
  idle.blocks |= 1;
  return apuram[0x0100 | ++regs.sp];
}

void SMP::writestack(uint8 data)
{
  tick();
  if(idle.watching) watch_write(0x0100 | regs.sp, data);
  apuram[0x0100 | regs.sp--] = data;
}

// These find out if a loop is idle, see watch_idle().

void SMP::watch_read(uint16 addr) {
  idle.blocks |= 1u << (addr >> 11);
  if(addr == 0xf3) idle.changed = true;
  if(addr >= 0xfd && addr <= 0xff) {
    const unsigned timer = addr - 0xfd;
    idle.timers |= 1 << timer;
    // Reading a timer clears it
    if(timer == 0 ? timer0.stage3_ticks : timer == 1 ? timer1.stage3_ticks : timer2.stage3_ticks) idle.changed = true;
  }
}

void SMP::watch_write(uint16 addr, uint8 data) {
  idle.blocks |= 1u << (addr >> 11);
  if(apuram[addr] != data) idle.changed = true;
  if((addr & 0xfff0) == 0x00f0 && (addr & 0xfffc) != 0x00f4) idle.changed = true;
}

void SMP::op_step() {
  #define op_readaddr(addr) read(addr)
  #define op_writeaddr(addr, data) write(addr, data)
  #define op_readpc() read(regs.pc++)
  #define op_readdp(addr) read((regs.p.p << 8) + ((addr) & 0xff))
  #define op_writedp(addr, data) write((regs.p.p << 8) + ((addr) & 0xff), data)
  #define op_readstack() readstack()
  #define op_writestack(data) writestack(data)

  if(opcode_cycle == 0)
  {
#ifdef DEBUGGER
    if (Settings.TraceSMP)
    {
      disassemble_opcode(tmp, regs.pc);
      S9xTraceMessage (tmp);
    }
#endif
    opcode_number = op_readpc();
  }

  switch(opcode_number) {
    #include "core/oppseudo_misc.cpp"
    #include "core/oppseudo_mov.cpp"
    #include "core/oppseudo_pc.cpp"
    #include "core/oppseudo_read.cpp"
    #include "core/oppseudo_rmw.cpp"
  }
}
