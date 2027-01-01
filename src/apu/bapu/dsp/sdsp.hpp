#include "SPC_DSP.h"
#include <stdio.h>

class DSP : public Processor {
public:
  inline uint8 read(uint8 addr) {
    synchronize ();
    return spc_dsp.read(addr);
  }

  inline void synchronize (void) {
    smp.update_dsp_clock ();
    held = 0;
    if (clock) {
      spc_dsp.run (clock);
      clock = 0;
    }
  }

  // Runs whole samples only, which is faster. Call catch_up() before something
  // else than time changes.
  inline void synchronize_samples (void) {
    smp.update_dsp_clock ();
    held = spc_dsp.clocks_in_sample (clock);
    if (held > clock)
      held = clock;
    if (clock > held) {
      spc_dsp.run (clock - held);
      clock = held;
    }
  }

  // Runs what synchronize_samples has left
  inline void catch_up (void) {
    if (held) {
      spc_dsp.run (held);
      clock -= held;
      held = 0;
    }
  }

  inline void write(uint8 addr, uint8 data) {
    synchronize ();
    spc_dsp.write(addr, data);
  }

  void save_state(uint8 **);
  void load_state(uint8 **);

  void power();
  void reset();

  DSP();

  SPC_DSP spc_dsp;
  int held;
};

extern DSP dsp;
