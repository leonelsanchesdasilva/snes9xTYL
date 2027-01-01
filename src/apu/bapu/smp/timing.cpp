// Returns whether stage3_ticks went up
template<unsigned cycle_frequency>
bool SMP::Timer<cycle_frequency>::advance(unsigned clocks) {
  bool counted = false;

  for(clocks += stage1_ticks; clocks >= cycle_frequency; clocks -= cycle_frequency) {
    if(enable == false) continue;
    if(++stage2_ticks != target) continue;

    stage2_ticks = 0;
    stage3_ticks = (stage3_ticks + 1) & 15;
    counted = true;
  }

  stage1_ticks = clocks;
  return counted;
}

// How long it takes until stage3_ticks goes up
template<unsigned cycle_frequency>
int SMP::Timer<cycle_frequency>::clocks_to_count() const {
  if(enable == false) return 0x7fffffff;
  return ((uint8)(target - stage2_ticks - 1) + 1) * cycle_frequency - stage1_ticks;
}

void SMP::update_timers() {
  const unsigned clocks = clock - timer_base;
  timer_base = clock;

  if(timer0.advance(clocks)) timers_counted |= 1;
  if(timer1.advance(clocks)) timers_counted |= 2;
  if(timer2.advance(clocks)) timers_counted |= 4;

  int next = 16 - timer2.stage1_ticks;
  if(next > 128 - timer0.stage1_ticks) next = 128 - timer0.stage1_ticks;
  if(next > 128 - timer1.stage1_ticks) next = 128 - timer1.stage1_ticks;
  timer_clock = clock + next;
}

void SMP::update_dsp_clock() {
  dsp.clock += clock - dsp_base;
  dsp_base = clock;
}

void SMP::clock_changed() {
  timer_base = dsp_base = clock;
  update_timers();
  wake();
}
