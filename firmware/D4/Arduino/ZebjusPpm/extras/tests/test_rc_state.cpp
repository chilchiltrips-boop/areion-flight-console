#include "ZebjusRcState.h"
#include <assert.h>
#include <stdio.h>

using Logic = ZebjusRcState;
using Status = Logic::Status;
using Reason = Logic::Reason;
using Mode = Logic::FlightMode;

struct Bench {
  Logic l;
  uint32_t t = 10000, seq = 0;
  uint16_t v[8] = {1500,1500,1000,1500,1000,1500,1500,1500};
  uint8_t count = 8;
  bool allowed = true;
  explicit Bench(Logic::Config c = Logic::Config{}) { assert(l.begin(c)); }
  const Logic::State& step(uint32_t delta = 20, bool running = true) {
    t += delta;
    return l.update(t, running, true, t, ++seq, count, v, allowed);
  }
  const Logic::State& run(uint32_t duration) {
    assert(duration % 20 == 0);
    for (uint32_t i = 0; i < duration; i += 20) step();
    return l.state();
  }
  void arm(uint32_t hold = 5000) {
    v[2] = 1000; v[3] = 1500; step();
    v[3] = 2000; step();
    assert(!l.state().armed);
    assert(run(hold - 20).status == Status::ArmHolding);
    assert(step().armed);
    assert(l.state().reason == Reason::ArmGesture);
  }
};

int main() {
  { Bench b; b.v[3] = 2000; b.step(); assert(!b.run(6000).armed); b.arm();
    b.v[3] = 1000; b.step();
    assert(b.run(980).armed);
    assert(!b.step().armed && b.l.state().reason == Reason::DisarmGesture);
    b.v[3] = 2000; b.step(); assert(!b.run(6000).armed);
    b.arm();
    b.v[3] = 1000; b.v[2] = 1500; b.step(); assert(b.run(2000).armed);
    b.v[2] = 1000; b.step(); assert(b.run(1000).reason == Reason::DisarmGesture);
  }
  { Bench b; b.v[2] = 1200; b.step(); b.v[3] = 2000; b.step(); assert(!b.run(6000).armed);
    b.v[2] = 1000; b.step(); assert(!b.run(6000).armed);
    b.v[3] = 1500; b.step(); b.v[3] = 2000; b.step(); b.run(1000);
    b.v[3] = 1500; b.step(); b.v[3] = 2000; b.step(); assert(!b.run(4980).armed);
    assert(b.step().armed);
  }
  { Bench b; b.arm(); assert(b.run(14980).armed);
    assert(!b.step().armed && b.l.state().reason == Reason::AutoDisarm);
    assert(!b.run(6000).armed);
  }
  { Bench b; b.arm(); b.v[3] = 1500; b.v[2] = 1500; b.step();
    assert(b.run(20000).armed);
    b.v[2] = 1000; b.step(); assert(b.run(10000).armed);
    b.v[2] = 1025; b.step(); assert(b.run(10000).armed);
    assert(b.run(5000).reason == Reason::AutoDisarm);
  }
  { Bench b; b.arm(); uint32_t cap = b.t;
    auto& stale = b.l.update(b.t + 100, true, true, cap, b.seq, b.count, b.v);
    assert(!stale.armed && !stale.signalValid && stale.status == Status::SignalLost);
    for (auto x : stale.channels) assert(x == 0);
    b.t += 100; b.step(); assert(!b.run(6000).armed);
    b.arm(); assert(!b.step(20,false).armed);
  }
  { Bench b; b.arm(); assert(!b.step(120).armed);
    assert(b.l.state().reason == Reason::UpdateTimeout);
    b.step(); assert(!b.run(6000).armed);
    b.arm(); b.allowed = false; assert(!b.step().armed && b.l.state().status == Status::Inhibited);
    b.allowed = true; b.step(); assert(!b.run(6000).armed);
    b.arm(); b.l.forceDisarm(); assert(!b.l.state().armed && b.l.state().reason == Reason::Manual);
  }
  { Bench b; b.arm(); b.t += 50;
    b.l.update(b.t, true, true, b.t - 50, b.seq, 8, b.v);
    b.t += 50;
    assert(!b.l.update(b.t, true, true, b.t, ++b.seq, 8, b.v).armed);
    assert(b.l.state().reason == Reason::SignalLost);
  }
  { Bench b; b.arm(); b.v[7] = 2200; assert(!b.step().signalValid);
    b.v[7] = 1500; b.step(); assert(!b.run(6000).armed);
    b.arm(); b.count = 6; assert(!b.step().armed);
    assert(b.l.state().channelCount == 6 && b.l.state().channels[7] == 0);
  }
  { Logic::Config c; c.expectedChannels = 6; Bench b(c); assert(!b.step().signalValid);
    b.count = 6; assert(b.step().signalValid); b.arm();
  }
  { Logic::Config c; c.reverse[0] = true; c.reverse[3] = true; c.reverse[7] = true;
    Bench b(c); b.v[0] = 1000; b.v[7] = 2000;
    auto& s = b.step(); assert(s.raw[0] == 1000 && s.channels[0] == 2000 && s.channels[7] == 1000);
    b.v[3] = 1000; b.step(); assert(b.run(5000).armed);
    b.v[3] = 2000; b.step(); assert(!b.run(1000).armed);
  }
  { Logic::Config c; c.armHoldMs = 200; c.disarmHoldMs = 200; c.autoDisarmMs = 0;
    c.requireFlightMode = true; Bench b(c); b.v[4] = 1500;
    b.step(); b.v[3] = 2000; b.step(); assert(!b.run(1000).armed);
    b.v[4] = 2000; b.v[3] = 1500; assert(b.step().flightMode == Mode::Rate);
    b.v[4] = 1500; assert(b.step().flightMode == Mode::Rate);
    b.arm(200); assert(b.run(30000).armed);
  }
  { Bench b; b.t = UINT32_MAX - 100; b.arm(); assert(b.l.state().armed); }
  { Logic l; Logic::Config c; c.yawRight=1500; assert(!l.begin(c));
    assert(l.state().status == Status::InitFailed);
    c = Logic::Config{}; c.yawChannel = 3; assert(!l.begin(c));
    c = Logic::Config{}; c.expectedChannels=3; assert(!l.begin(c));
    c = Logic::Config{}; c.signalTimeoutMs=0; assert(!l.begin(c));
    c = Logic::Config{}; c.armHoldMs=0; assert(!l.begin(c));
  }
  { Bench b; b.step(); b.v[3] = 2000; b.step(); auto cap = b.t;
    for(int i=1; i<5; ++i) {
      auto& s=b.l.update(cap+i*20,true,true,cap,b.seq,8,b.v);
      assert(s.armElapsedMs==0 && !s.armed);
    }
  }
  puts("All RC policy tests passed.");
}
