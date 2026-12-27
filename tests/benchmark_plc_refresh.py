#!/usr/bin/env python3
"""Compare production PLC scalar refresh methods with a mock asyn endpoint.

Measures dispatch cost, not full IOC latency or real asyn callback cost.
Both revisions are compiled with identical flags; samples are batch averages.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--baseline', default='v11.2.5_RC2')
parser.add_argument('--candidate', default='HEAD')
args = parser.parse_args()

def git(*argv):
    return subprocess.check_output(['git', *argv], cwd=ROOT, text=True)

def method(ref):
    source = git('show', ref + ':devEcmcSup/plc/ecmcPLCDataIF.cpp')
    start = source.index('int ecmcPLCDataIF::updateAsyn(int force)')
    return source[start:source.index('\n}', start)+2]

program = r'''
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <vector>
enum { configurationDiagnostic = 1 };
struct Item {
    bool linked, callback;
    uint64_t refreshes = 0;
    bool linkedToAsynClient() { return linked; }
    bool hasDataUpdatedCallbacks() { return callback; }
    __attribute__((noinline)) void refreshParamRT(int) {
        ++refreshes;
        asm volatile("" : : "r"(this) : "memory");
    }
};
struct ecmcPLCDataIF {
    Item* asynDataItem_;
    int readOnly_ = 0;
    __attribute__((noinline)) int updateAsyn(int force);
};
METHOD
int main() {
    using Clock = std::chrono::steady_clock;
    for (int n : {16, 256, 1000, 4096}) {
        for (int percent : {0, 10, 50, 100}) {
            std::vector<Item> items(n);
            std::vector<ecmcPLCDataIF> vars(n);
            int consumers = 0;
            for (int i=0; i<n; ++i) {
                items[i].linked = i%100 < percent && i%2 == 0;
                items[i].callback = i%100 < percent && i%2 != 0;
                consumers += items[i].linked || items[i].callback;
                vars[i].asynDataItem_ = &items[i];
            }
            for (auto& v : vars) v.updateAsyn(1);
            for (auto& item : items) { assert(item.refreshes == 1); item.refreshes = 0; }
            for (int j=0; j<100; ++j) for (auto& v : vars) v.updateAsyn(0);
            for (auto& item : items) item.refreshes = 0;
            std::vector<double> samples;
            samples.reserve(1000);
            for (int j=0; j<1000; ++j) {
                auto start = Clock::now();
                for (int k=0; k<20; ++k) for (auto& v : vars) v.updateAsyn(0);
                auto end = Clock::now();
                samples.push_back(std::chrono::duration<double,std::nano>(end-start).count()/20);
            }
            uint64_t refreshes = 0;
            for (auto& item : items) {
                if (item.linked || item.callback) assert(item.refreshes == 20000);
                refreshes += item.refreshes;
            }
            std::sort(samples.begin(),samples.end());
            double sum=0; for(double s:samples) sum+=s;
            std::cout << n << ' ' << percent << ' ' << consumers << ' '
                      << refreshes/20000 << ' ' << sum/samples.size() << ' '
                      << samples[500] << ' ' << samples[989] << ' '
                      << samples[998] << ' ' << samples.back() << '\n';
        }
    }
}
'''
with tempfile.TemporaryDirectory() as d:
    directory = Path(d)
    results = {}
    for label, ref in [('baseline', args.baseline), ('candidate', args.candidate)]:
        src = directory / (label + '.cpp')
        exe = directory / label
        src.write_text(program.replace('METHOD', method(ref)))
        subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-O2',
                        '-UNDEBUG', str(src), '-o', str(exe)], check=True)
        rows = []
        for line in subprocess.check_output([str(exe)], text=True).splitlines():
            n, percent, consumers, refreshes, *times = line.split()
            rows.append(dict(variables=int(n), consumer_percent=int(percent),
                             consumers=int(consumers), refreshes_per_scan=int(refreshes),
                             **dict(zip(('mean_ns','median_ns','p99_ns','p999_ns','max_ns'),
                                        map(float,times)))))
        results[label] = dict(commit=git('rev-parse', ref).strip(), rows=rows)
    comparisons = []
    for b,c in zip(results['baseline']['rows'],results['candidate']['rows']):
        assert b['variables'] == c['variables']
        assert c['refreshes_per_scan'] == c['consumers'], c
        comparisons.append(dict(variables=c['variables'], consumer_percent=c['consumer_percent'],
                                median_ratio=c['median_ns']/b['median_ns'],
                                refreshes_saved=b['refreshes_per_scan']-c['refreshes_per_scan']))
    print(json.dumps(dict(scope='mock asyn dispatch; batch-average ns per scan',
                          **results, comparisons=comparisons), indent=2))
