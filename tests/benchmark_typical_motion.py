#!/usr/bin/env python3
"""A/B benchmark of production motion code, using configurable offline virtual axes.

Run on the same machine, compiler and CPU affinity for both revisions.
No IOC, EtherCAT master, real asyn callbacks or RT scheduler is created.
Results are motion-side CPU time per configured axis-group cycle, NOT whole IOC time.
"""
import argparse
import io
import json
import os
from pathlib import Path
import statistics
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--baseline', default='fd12af5eacf26bd0571674bbf908ad539adb5ea3')
parser.add_argument('--candidate', default='HEAD')
parser.add_argument('--allow-trajectory-differences', action='store_true',
                    help='Report intentional trace differences instead of requiring bitwise identity')
parser.add_argument('--runs', type=int, default=7)
parser.add_argument('--axes', type=int, default=10)
parser.add_argument('--rate', type=int, choices=(1000, 2000), default=1000)
args = parser.parse_args()
if not 1 <= args.axes <= 100:
    parser.error('axes must be between 1 and 100')
if args.runs < 3:
    parser.error('at least three runs required')

MAIN = r'''
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <cstdint>
#include <vector>
int main(int argc, char **argv) {
  const int moving = argc > 1 ? std::atoi(argv[1]) : 0;
  // Mode 2 repeatedly traverses a short triangular position profile.
  // Each block lasts 0.5 s or 1 s, comfortably longer than the move.
  const bool positionWorkload = moving == 2;
  std::vector<std::unique_ptr<Rig>> axes;
  for (int i=0;i<BENCH_AXES;++i) {
    auto r=std::make_unique<Rig>(true,false,i%2==0,false,false);
    CHECK(r->axis->getPrimEnc()->setPowerEnable(false)==0);
    CHECK(r->axis->setEnableAutoEnable(false)==0);
    CHECK(r->axis->setRealTimeStarted(true)==0);
    r->ready=1; r->alarm=0;
    for(int j=0;j<2500*BENCH_RATE/1000;++j) r->axis->execute(true);
    CHECK(!r->axis->getInStartupPhase());
    CHECK(!r->axis->getErrorID());
    CHECK(r->axis->setEnable(true)==0);
    for(int j=0;j<100*BENCH_RATE/1000;++j) r->axis->execute(true);
    CHECK(r->axis->getEnabled());
    if(moving == 1 && i<(BENCH_AXES+1)/2) CHECK(r->axis->moveVelocity(.2,1,1)==0);
    axes.push_back(std::move(r));
  }
  // Untimed deterministic cycle-by-cycle trace, separate from benchmark.
  if (argc>2 && std::atoi(argv[2])) {
    std::cout<<std::setprecision(17);
    for(int cycle=0;cycle<5000;++cycle) {
      for(size_t i=0;i<axes.size();++i) {
        auto &r=*axes[i];
        if(positionWorkload) {
          if(cycle%1000==0) {
            const double target=(cycle/1000)%2==0 ? 10.02 : 10.0;
            CHECK(r.axis->moveAbsolutePosition(target,.2,1,1)==0);
          }
        } else {
          if(cycle==500 && i==0) r.axis->stopMotion(0);
          if(cycle==1000 && i==1) r.axis->stopMotion(1);
          if(cycle==1500 && i==1) r.axis->setEnable(true);
          if(cycle==2000 && i==2) r.axis->moveAbsolutePosition(10.3,.2,1,1);
          if(cycle==3000 && i==3) r.axis->moveVelocity(-.1,1,1);
          if(cycle==4000 && i==3) r.axis->stopMotion(0);
        }
        r.physical+=r.axis->getAxisStatusDataPtr()->currentVelocitySetpoint*BENCH_DT;
        r.raw=static_cast<uint32_t>(std::llround(r.physical*1000));
        r.axis->execute(true);
        if(positionWorkload && cycle%1000==999) {
          const double target=(cycle/1000)%2==0 ? 10.02 : 10.0;
          CHECK(!r.axis->getBusy());
          CHECK(std::abs(r.axis->getAxisStatusDataPtr()->currentPositionSetpoint-target)<=BENCH_ENDPOINT_TOL);
        }
        const auto *v=r.axis->getAxisStatusDataPtr();
        std::cout<<"TRACE "<<cycle<<" "<<i<<" "<<v->currentPositionActual<<" "
          <<v->currentPositionSetpoint<<" "<<v->currentVelocityActual<<" "
          <<v->currentVelocitySetpoint<<" "<<r.axis->getEnable()<<" "
          <<r.axis->getEnabled()<<" "<<r.axis->getBusy()<<" "<<r.axis->getExecute()
          <<" "<<r.axis->getErrorID()<<" "<<r.axis->getMon()->getAtTarget()<<"\n";
      }
    }
    return 0;
  }
  constexpr int batches=100, cycles=1000;
  double checksum=0;
  std::vector<double> samples;
  samples.reserve(batches);
  for(int b=0;b<batches;++b) {
    const auto start=std::chrono::steady_clock::now();
    for(int cycle=0;cycle<cycles;++cycle) {
      for(size_t i=0;i<axes.size();++i) {
        auto &r=*axes[i];
        if(positionWorkload && cycle==0) {
          const double target=b%2==0 ? 10.02 : 10.0;
          CHECK(r.axis->moveAbsolutePosition(target,.2,1,1)==0);
        }
        if(positionWorkload || (moving == 1 && i<(BENCH_AXES+1)/2)) {
          r.physical += r.axis->getAxisStatusDataPtr()->currentVelocitySetpoint*BENCH_DT;
          r.raw=static_cast<uint32_t>(std::llround(r.physical*1000));
        }
        r.axis->execute(true);
      }
    }
    const auto stop=std::chrono::steady_clock::now();
    samples.push_back(std::chrono::duration<double,std::nano>(stop-start).count()/cycles);
    if(positionWorkload) {
      const double target=b%2==0 ? 10.02 : 10.0;
      for(auto &r:axes) {
        CHECK(!r->axis->getErrorID());
        CHECK(!r->axis->getBusy());
        CHECK(std::abs(r->axis->getAxisStatusDataPtr()->currentPositionSetpoint-target)<=BENCH_ENDPOINT_TOL);
        CHECK(std::abs(r->axis->getAxisStatusDataPtr()->currentVelocitySetpoint)<1e-12);
        CHECK(std::abs(r->axis->getPrimEnc()->getActPos()-target)<=.002);
      }
    }
  }
  for(auto &r:axes) {
    CHECK(!r->axis->getErrorID());
    checksum+=r->axis->getPrimEnc()->getActPos();
  }
  std::cout<<std::setprecision(17)<<checksum;
  for(double v:samples) std::cout<<" "<<v;
  std::cout<<"\n";
}
'''
def checkout(revision, target):
    sha = subprocess.check_output(['git','-C',str(ROOT),'rev-parse',revision],text=True).strip()
    archive = subprocess.check_output(['git','-C',str(ROOT),'archive',sha])
    target.mkdir()
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        tar.extractall(target, filter='data')
    return sha

def build(tree, work, baseline=False):
    work.mkdir()
    sup=tree/'devEcmcSup'
    prefix=(tree/'tests/encoder-power/encoder_power_checks.cpp').read_text().split('int main() {',1)[0]
    constructor = '(&port,1,.001,ECMC_TRAPETZ)'
    if prefix.count(constructor) != 1:
        raise RuntimeError('Unsupported offline Rig constructor in selected revision')
    prefix = prefix.replace(constructor, '(&port,1,BENCH_DT,ECMC_TRAPETZ)')
    defines = f'#define BENCH_AXES {args.axes}\n#define BENCH_RATE {args.rate}\n#define BENCH_DT (1.0/BENCH_RATE)\n'
    # RC2 may stop short of the exact setpoint; permit at most one simulated
    # encoder count (scale 1/1000). The candidate must still reach the target.
    endpoint_tol = .001 if baseline and args.allow_trajectory_differences else 1e-9
    defines += f'#define BENCH_ENDPOINT_TOL {endpoint_tol}\n'
    (work/'bench.cpp').write_text(defines+prefix+MAIN)
    sources=[tree/'tools/plc-test/offline/motion_support.cpp',sup/'main/ecmcError.cpp']
    sources += [sup/'com'/f'{n}.cpp' for n in ('ecmcDataLink','ecmcDataAccess','ecmcDataItem')]
    if (sup/'motion/ecmcExcitationManager.cpp').exists():
        sources.append(sup/'motion/ecmcExcitationManager.cpp')
    sources += [sup/'motion'/f'{n}.cpp' for n in (
        'ecmcAxisBase','ecmcAxisVirt','ecmcAxisData','ecmcAxisSequencer','ecmcEncoder',
        'ecmcMonitor','ecmcTrajectoryBase','ecmcTrajectoryTrapetz','ecmcFilter',
        'ecmcMotionUtils','ecmcPositionCompare','ecmcPIDController','ecmcAxisPVTSequence')]
    includes=[tree/'tools/plc-test/offline']+[sup/n for n in ('motion','main','misc','com','ethercat','sequence')]
    quote=lambda paths:' '.join('"'+str(p)+'"' for p in paths)
    (work/'CMakeLists.txt').write_text(
        'cmake_minimum_required(VERSION 3.16)\nproject(TypicalMotionBench LANGUAGES CXX)\n'
        'set(CMAKE_CXX_STANDARD 17)\ninclude_directories('+quote(includes)+')\n'
        'add_executable(bench bench.cpp '+quote(sources)+')\n')
    subprocess.run(['cmake','-S',str(work),'-B',str(work/'build'),
                    '-DCMAKE_BUILD_TYPE=Release',
                    '-DCMAKE_CXX_COMPILER='+os.environ.get('CXX','g++')],check=True,stdout=subprocess.DEVNULL)
    subprocess.run(['cmake','--build',str(work/'build'),'--parallel','2'],check=True,stdout=subprocess.DEVNULL)
    return work/'build/bench'

with tempfile.TemporaryDirectory(prefix='ecmc-typical-motion-bench-') as directory:
    work=Path(directory)
    revisions={}
    binaries={}
    for name,revision in [('before',args.baseline),('after',args.candidate)]:
        revisions[name]=checkout(revision,work/(name+'-source'))
        binaries[name]=build(work/(name+'-source'),work/(name+'-build'),baseline=(name=='before'))
    result={'revisions':revisions,'axes':args.axes,'sample_period_us':1000000/args.rate,
            'scope':'offline virtual motion axes only; no real EtherCAT/asyn transport'}
    for moving in ((0,1,2) if args.allow_trajectory_differences else (0,1)):
        trace_name = ("idle_trace", "moving_trace", "position_trace")[moving]
        workload_name = ("enabled_idle", "mixed_moving_idle", "repeated_position_moves")[moving]
        traces={}
        for mode in ('before','after'):
            output=subprocess.check_output([str(binaries[mode]),str(moving),'1'],text=True)
            traces[mode]=[line for line in output.splitlines() if line.startswith('TRACE ')]
            if len(traces[mode])!=(5000*args.axes):
                raise RuntimeError('Incomplete axis execution trace')
        mismatches=0
        max_delta=[0.0]*4
        for index,(before,after) in enumerate(zip(traces['before'],traces['after'])):
            a,b=before.split(),after.split()
            if a[:3]!=b[:3] or int(a[11]) or int(b[11]):
                raise RuntimeError(f'Axis trace identity or error at {index}: {before} / {after}')
            if before!=after:
                mismatches+=1
                if not args.allow_trajectory_differences:
                    raise RuntimeError(f'Axis trace mismatch at {index}: {before} != {after}')
            for j in range(4):
                delta=abs(float(a[3+j])-float(b[3+j]))
                if not __import__('math').isfinite(delta):
                    raise RuntimeError('Nonfinite trace difference')
                max_delta[j]=max(max_delta[j],delta)
        result[trace_name]={
            'matched_axis_cycles':5000*args.axes-mismatches,'different_axis_cycles':mismatches,
            'max_abs_delta_pos_actual_set_vel_actual_set':max_delta}
        if moving == 2:
            endpoint_errors = {}
            for mode, trace in traces.items():
                endpoint_errors[mode] = {'position_setpoint': 0.0, 'position_actual': 0.0}
                for line in trace:
                    fields = line.split()
                    cycle = int(fields[1])
                    if cycle % 1000 != 999:
                        continue
                    target = 10.02 if (cycle // 1000) % 2 == 0 else 10.0
                    for field, name in ((3,'position_actual'),(4,'position_setpoint')):
                        endpoint_errors[mode][name] = max(endpoint_errors[mode][name],
                                                           abs(float(fields[field])-target))
            result[trace_name]['max_endpoint_error'] = endpoint_errors
        samples={'before':[],'after':[]}
        checksums={}
        batch_samples={'before':[],'after':[]}
        paired=[]
        for run in range(args.runs):
            pair={}
            for mode in (('before','after') if run%2==0 else ('after','before')):
                values=list(map(float,subprocess.check_output(
                    [str(binaries[mode]),str(moving)],text=True).strip().splitlines()[-1].split()))
                checksum=values[0]
                if mode in checksums and checksums[mode]!=checksum:
                    raise RuntimeError('Non-reproducible final position')
                checksums[mode]=checksum
                batch_samples[mode].extend(v/1000 for v in values[1:])
                samples[mode].append(statistics.median(values[1:])/1000)
                pair[mode]=samples[mode][-1]
            paired.append(pair['before']-pair['after'])
        if not args.allow_trajectory_differences and abs(checksums['before']-checksums['after'])>1e-9:
            raise RuntimeError('Final encoder positions differ')
        med={k:statistics.median(v) for k,v in samples.items()}
        result[workload_name]={
            'median_us_per_cycle':med,'paired_savings_us':statistics.median(paired),
            'motion_reduction_percent':100*(1-med['after']/med['before']),
            'max_run_median_us':{k:max(v) for k,v in samples.items()},
            'run_medians_us':samples,'final_position_checksum':checksums,
            'mean_batch_cycle_us':{k:statistics.mean(v) for k,v in batch_samples.items()},
            'p99_batch_cycle_us':{k:statistics.quantiles(v,n=100,method='inclusive')[98] for k,v in batch_samples.items()},
            'max_batch_cycle_us':{k:max(v) for k,v in batch_samples.items()}}
    print(json.dumps(result,indent=2))
