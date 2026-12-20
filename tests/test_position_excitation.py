"""Compile and exercise the independent RT excitation generator."""
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest


class PositionExcitationTests(unittest.TestCase):
    def test_generator(self):
        compiler = shutil.which(os.environ.get("CXX", "c++"))
        if not compiler:
            self.skipTest("C++ compiler unavailable")
        include = pathlib.Path(__file__).resolve().parents[1] / "devEcmcSup/motion"
        source = r'''
#include "ecmcPositionExcitation.h"
#include "ecmcExcitationOwnership.h"
#include <cassert>
#include <cmath>
#include <limits>
int main() {
    ecmcExcitationOwnership owner;
    assert(!owner.acquire());
    assert(!owner.select(-1));
    assert(owner.select(1));
    assert(owner.acquire());
    assert(owner.active() && owner.ownerAxis() == 1);
    assert(!owner.select(2));
    assert(!owner.clearSelection());
    assert(!owner.acquire());
    assert(!owner.release(2, true));
    assert(!owner.release(1, false));
    assert(owner.release(1, true));
    assert(owner.select(2));
    assert(owner.acquire());
    assert(owner.release(2, true));
    assert(owner.clearSelection());
    assert(!owner.acquire());
    using Exc = ecmcPositionExcitation;
    for (bool step : {false, true}) {
      double v, a;
      assert(Exc::broadbandBounds(1000, 1, 20, .01, 2, .2, step, v, a));
      Exc g;
      assert(!g.configureBroadband(1000, 1, 20, .01, 2, .02, v, a, 0, step));
      assert(g.configureBroadband(1000, 1, 20, .01, 2, .02, v, a, .2, step));
      assert(g.start());
      for (int i=0; i<=2000; ++i) {
        auto s = g.nextSample();
        assert(std::abs(s.position) <= .010000000001);
        assert(std::abs(s.velocity) <= v*(1+1e-12));
        assert(std::abs(s.acceleration) <= a*(1+1e-12));
        if (step && i==1000) assert(s.position==.01 && s.velocity==0);
        if (i==0 || i==2000)
          assert(s.position==0 && s.velocity==0 && s.acceleration==0);
      }
      assert(g.completed());
      // Reconfiguring a reused generator must restore sine after step/chirp.
      assert(g.configure(1000, 5, .01, 2, .02, 10, 100, .2));
      assert(g.start());
      double trough=0;
      for (int i=0;i<=2000;++i) trough=std::min(trough,g.next());
      assert(trough < -.009);

    }
    // Discrete step, two single-cycle edges, bounded discrete derivatives.
    for (double rate : {500.,1000.,2000.}) {
      Exc step;
      const double amp=.0001, duration=2;
      double v,a;
      assert(Exc::stepBounds(rate,amp,v,a));
      assert(step.configureStep(rate,amp,duration,amp,v*.99,a));
      assert(step.configureStep(rate,amp,duration,amp,v,a*.99));
      assert(step.configureStep(rate,amp,duration,amp,v,a));
      assert(step.referenceStep() && step.start());
      double previous=0, previousV=0;
      int edges=0;
      const int count=static_cast<int>(rate*duration), rise=count/4, fall=count-rise;
      for(int i=0;i<=count;++i) {
        const auto sample=step.nextSample();
        const double expected=i>=rise && i<fall ? amp : 0;
        assert(sample.position==expected);
        assert(std::abs(sample.velocity-(sample.position-previous)*rate)<1e-12);
        assert(std::abs(sample.acceleration-(sample.velocity-previousV)*rate)<1e-9);
        assert(std::abs(sample.velocity)<=v && std::abs(sample.acceleration)<=a);
        if(sample.position!=previous) ++edges;
        if(i<count) assert(step.phase()==(i<rise?1:i<fall?2:3));
        previous=sample.position; previousV=sample.velocity;
      }
      assert(edges==2 && step.completed());
      assert(step.configure(1000,5,.001,2,.01,1,20,.2));
      assert(!step.referenceStep());
    }
    const double trap = Exc::stoppingMargin(2, 0, 4, 0, .001, .01);
    assert(std::abs(trap - .512) < 1e-12);
    const double jerk = Exc::stoppingMargin(2, 0, 4, 40, .001, .01);
    assert(jerk > trap);
    assert(Exc::stoppingMargin(2, 1, 4, 40, .001, .01) > jerk);
    assert(Exc::stoppingMargin(2, 0, 4, 20, .001, .01) > jerk);
    assert(Exc::stoppingMargin(2, 0, 0, 40, .001, .01) < 0);
    assert(Exc::stoppingMargin(2, 0, 4, -1, .001, .01) < 0);
    assert(Exc::stoppingMargin(2, 0, 4, 40, 0, .01) < 0);
    assert(Exc::stoppingMargin(2, 0, 4, 40, .001, -1) < 0);
    assert(Exc::stoppingMargin(std::numeric_limits<double>::infinity(),
                               0, 4, 40, .001, .01) < 0);
    // Regression: a small sine within +/-1 EGU must not reserve
    // the entire permitted offset or use unrelated allowed derivatives.
    double vBound, aBound;
    assert(Exc::waveformBounds(1000, 1, .05, 0, vBound, aBound));
    assert(vBound >= .05*2*std::acos(-1.) && vBound < .409);
    assert(aBound >= .05*4*std::acos(-1.)*std::acos(-1.) && aBound < 3.46);
    for (double f : {1., 2., 5., 10., 50., 100.}) {
      for (double ramp : {0., .013, .1, .37, 1.}) {
        double v, a;
        assert(Exc::waveformBounds(1000, f, .01, ramp, v, a));
        Exc probe;
        assert(probe.configure(1000, f, .01, 4, .01, v, a, ramp));
        assert(probe.start());
        while (probe.active()) {
          const auto s = probe.nextSample();
          assert(std::abs(s.velocity) <= v*(1+1e-12));
          assert(std::abs(s.acceleration) <= a*(1+1e-12));
        }
      }
    }
    const double margin = Exc::stoppingMargin(vBound, aBound, 4, 0, .001, .1);
    assert(margin > .1 && .05 + margin < 1);
    assert(.05 + margin > .1); // narrow limits must still reject
    assert(!Exc::waveformBounds(1000, 0, .05, 0, vBound, aBound));
    Exc screenshot;
    assert(screenshot.configure(1000, 1, .05, 10, 1, .41, 4));
    assert(screenshot.configure(1000, 1, .05, 10, 2, .5, 4));
    assert(!screenshot.configure(1000, 1, .05, 10, 1, .3, 4));
    ecmcPositionExcitation g;
    assert(!g.start());
    assert(!g.configure(1000, 101, .01, 1, 1, 100, 10000));
    assert(!g.configure(1000, 10, .01, 1, .009, 100, 10000));
    assert(!g.configure(1000, 10, .01, 1, 1, .01, 10000));
    assert(!g.configure(1000, 10, .01, 1, 1, 100, 1));
    assert(!g.configure(1000, 10, .01, 1, 1, 100, 10000, .5));
    assert(!g.configure(1000, 10, std::numeric_limits<double>::quiet_NaN(),
                        1, 1, 100, 10000));
    assert(g.configure(1000, 10, .01, 1, .021, 1.1, 80));
    assert(g.start());
    assert(!g.start());
    assert(!g.configure(1000, 10, .01, 1, 1, 100, 10000));
    auto first = g.nextSample();
    assert(first.position == 0 && first.velocity == 0 && first.acceleration == 0);
    for (int i=1; i<=1000; ++i) {
        auto s = g.nextSample();
        assert(s.position >= -.010000000001 && s.position <= .010000000001);
        assert(std::abs(s.velocity) <= 1.1);
        assert(std::abs(s.acceleration) <= 80);
        if (i==225) assert(std::abs(s.position-.01)<1e-12);
        if (i==275) assert(std::abs(s.position+.01)<1e-12);
        if (i==1000) assert(s.position==0 && s.velocity==0 && s.acceleration==0);
    }
    assert(!g.active());
    assert(g.completed());
    assert(g.progress() == 100);
    assert(g.start());
    assert(!g.completed());
    assert(g.progress() == 0);
    g.abort();
    assert(!g.active());
    assert(g.nextSample().position==0);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            src = pathlib.Path(tmp) / "test.cpp"
            exe = pathlib.Path(tmp) / "test"
            src.write_text(source)
            subprocess.run([compiler, "-std=c++11", "-Wall", "-Wextra",
                            "-Werror", "-I", str(include), str(src),
                            "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    unittest.main()
