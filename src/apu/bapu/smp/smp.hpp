class SMP : public Processor {
public:
  static const uint8 iplrom[64];
  uint8 *apuram;

  unsigned port_read(unsigned port);
  void port_write(unsigned port, unsigned data);

  unsigned mmio_read(unsigned addr);
  void mmio_write(unsigned addr, unsigned data);

  void enter();
  void power();
  void reset();

  void load_state(uint8 **);
  void save_state(uint8 **);
  void save_spc (uint8 *);
  SMP();
  ~SMP();

//private:
  struct Flags {
    bool n, v, p, b, h, i, z, c;

    alwaysinline operator unsigned() const {
      return (n << 7) | (v << 6) | (p << 5) | (b << 4)
           | (h << 3) | (i << 2) | (z << 1) | (c << 0);
    };

    alwaysinline unsigned operator=(unsigned data) {
      n = data & 0x80; v = data & 0x40; p = data & 0x20; b = data & 0x10;
      h = data & 0x08; i = data & 0x04; z = data & 0x02; c = data & 0x01;
      return data;
    }

    alwaysinline unsigned operator|=(unsigned data) { return operator=(operator unsigned() | data); }
    alwaysinline unsigned operator^=(unsigned data) { return operator=(operator unsigned() ^ data); }
    alwaysinline unsigned operator&=(unsigned data) { return operator=(operator unsigned() & data); }
  };

  unsigned opcode_number;
  unsigned opcode_cycle;

  uint16 rd, wr, dp, sp, ya, bit;

  struct Regs {
    uint16 pc;
    uint8 sp;
    union {
      uint16 ya;
#ifndef __BIG_ENDIAN__
      struct { uint8 a, y; } B;
#else
      struct { uint8 y, a; } B;
#endif
    };
    uint8 x;
    Flags p;
  } regs;

  struct Status {
    //$00f1
    bool iplrom_enable;

    //$00f2
    unsigned dsp_addr;

    //$00f8,$00f9
    unsigned ram00f8;
    unsigned ram00f9;
  } status;

  template<unsigned frequency>
  struct Timer {
    bool enable;
    uint8 target;
    uint8 stage1_ticks;
    uint8 stage2_ticks;
    uint8 stage3_ticks;

    inline bool advance(unsigned clocks);
    inline int clocks_to_count() const;
  };

  Timer<128> timer0;
  Timer<128> timer1;
  Timer< 16> timer2;

  // stage1_ticks are only up to date at timer_base. At timer_clock, the first
  // of them is complete.
  int32 timer_base, timer_clock;
  unsigned timers_counted;	// bit n: stage3_ticks of timer n went up

  // dsp.clock is only up to date at this clock
  int32 dsp_base;

  // A program that waits for a timer or for the main CPU repeats the same
  // opcodes. Once a pass through such a loop has changed nothing, the next ones
  // won't either, until a timer or a port does. They are skipped.
  struct Idle {
    int period;		// clocks of a pass, or 0
    bool watching;	// whether a pass is being watched, since start
    bool changed;	// it did something that the next one may not do
    int opcodes, clocks;
    unsigned timers;	// those it reads
    unsigned blocks;	// bit n: it uses RAM at n * 2 KB
    uint16 last_pc;	// at the end of the last call
    uint16 pc, ya;
    uint8 sp, x;
    unsigned p;
  } idle;

  // Time passes for the main CPU
  inline void run_for(int clocks) {
    clock -= clocks;
    timer_base -= clocks;
    timer_clock -= clocks;
    dsp_base -= clocks;
  }

  // The main CPU has changed a port
  inline bool is_idle() const { return idle.period != 0; }
  inline void wake() { idle.period = 0; idle.watching = false; }

  void update_timers();
  void update_dsp_clock();
  void clock_changed();		// call after setting clock or the timers

  void skip_idle();
  void watch_idle();

  alwaysinline void tick();
  alwaysinline void tick(unsigned clocks);
  alwaysinline void op_io();
  alwaysinline void op_io(unsigned clocks);
  uint8 read(uint16 addr);
  void write(uint16 addr, uint8 data);
  uint8 readstack();
  void writestack(uint8 data);
  void watch_read(uint16 addr);
  void watch_write(uint16 addr, uint8 data);
  void op_step();
  static const unsigned cycle_count_table[256];
  uint64 cycle_table_cpu[256];
  unsigned cycle_table_dsp[256];
  uint64 cycle_step_cpu;

  inline uint8  op_adc (uint8  x, uint8  y);
  inline uint16 op_addw(uint16 x, uint16 y);
  inline uint8  op_and (uint8  x, uint8  y);
  inline uint8  op_cmp (uint8  x, uint8  y);
  inline uint16 op_cmpw(uint16 x, uint16 y);
  inline uint8  op_eor (uint8  x, uint8  y);
  inline uint8  op_inc (uint8  x);
  inline uint8  op_dec (uint8  x);
  inline uint8  op_or  (uint8  x, uint8  y);
  inline uint8  op_sbc (uint8  x, uint8  y);
  inline uint16 op_subw(uint16 x, uint16 y);
  inline uint8  op_asl (uint8  x);
  inline uint8  op_lsr (uint8  x);
  inline uint8  op_rol (uint8  x);
  inline uint8  op_ror (uint8  x);
#ifdef DEBUGGER
  void disassemble_opcode(char *output, uint16 addr);
  inline uint8 disassemble_read(uint16 addr);
  inline uint16 relb(int8 offset, int op_len);
#endif
};

extern SMP smp;
