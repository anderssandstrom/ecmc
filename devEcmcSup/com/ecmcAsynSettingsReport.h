#ifndef ECMC_ASYN_SETTINGS_REPORT_H
#define ECMC_ASYN_SETTINGS_REPORT_H
#include "ecmcAsynRefreshBalance.h"
#include <map>
#include <utility>
#include <tuple>
namespace ecmcAsynSettings {
struct Filter { enum Mode { All, Auto, None, Explicit } mode=All; int group=-1; };
inline bool parseFilter(const char* value, Filter& f) {
  f=Filter{};
  if (!value || !*value || !strcmp(value,"all") || !strcmp(value,"*")) return true;
  if (!strcmp(value,"auto") || !strcmp(value,"-1")) { f.mode=Filter::Auto; return true; }
  if (!strcmp(value,"none")) { f.mode=Filter::None; return true; }
  if (!ecmcAsynRefreshBalance::parseGroup(value,f.group) || f.group<0) return false;
  f.mode=Filter::Explicit; return true;
}
inline bool matches(const Filter& f,bool grouped,bool valid,int group) {
  switch(f.mode) {
    case Filter::All: return true;
    case Filter::Auto: return grouped && valid && group==-1;
    case Filter::None: return !grouped;
    case Filter::Explicit: return grouped && valid && group==f.group;
  }
  return false;
}
struct Row {
  std::string name,port,type,group;
  double ms;
  int cycles,phase;
  bool intr,linked,array;
};
inline std::string object(const std::string& name) {
  char env[64];
  if (!ecmcAsynRefreshBalance::objectGroupEnv(name.c_str(),true,env)) return "(other)";
  const auto first=name.find('.');
  const auto end=name.compare(0,2,"ec")==0 ? name.find('.',first+1) : first;
  return name.substr(0,end);
}
inline int phase(const Row& r) {
  return r.intr && !r.array && r.phase>=0 ? r.phase : -1;
}
inline void print(FILE* fp,std::vector<Row>& rows,const char* mode,int details=0) {
  fprintf(fp,"ASYN stagger: %s | initialized parameters: %zu\n",mode,rows.size());
  using Key=std::tuple<std::string,std::string,int,int>;
  std::map<Key,unsigned> groups;
  std::map<std::pair<int,int>,unsigned> counts;
  unsigned unassigned=0;
  for (const auto& r:rows) {
    const int offset=phase(r);
    ++groups[Key(r.group,details==1 ? object(r.name) : "",r.cycles,offset)];
    if (offset>=0) ++counts[{r.cycles,offset}];
    else ++unassigned;
  }
  if (details==2) {
    std::sort(rows.begin(),rows.end(),[](const Row& a,const Row& b) {
      if (a.name!=b.name) return a.name<b.name;
      return a.port<b.port;
    });
    size_t width=9;
    for (const auto& r:rows) width=std::max(width,r.name.size());
    fprintf(fp,"%-*s %11s %9s %7s %7s %6s %6s %-16s %s\n",
            int(width),"Parameter","Group","ms","Cycles","Phase","I/O","Linked","Type","Port");
    for (const auto& r:rows) {
      const std::string offset=r.phase<0 ? "-" : std::to_string(r.phase);
      fprintf(fp,"%-*s %11s %9.3g %7d %7s %6s %6s %-16s %s\n",
              int(width),r.name.c_str(),r.group.c_str(),r.ms,r.cycles,offset.c_str(),
              r.intr?"yes":"no",r.linked?"yes":"no",r.type.c_str(),r.port.c_str());
    }
  } else {
    fprintf(fp,"\nParameters by configured group, period and offset:\n");
    if (details==1) fprintf(fp,"%-12s ","Object");
    fprintf(fp,"%11s %7s %7s %8s\n","Group","Cycles","Offset","Count");
    for (const auto& entry:groups) {
      const auto& key=entry.first;
      if (details==1) fprintf(fp,"%-12s ",std::get<1>(key).c_str());
      const auto offset=std::get<3>(key)<0 ? std::string("-") : std::to_string(std::get<3>(key));
      fprintf(fp,"%11s %7d %7s %8u\n",std::get<0>(key).c_str(),std::get<2>(key),
              offset.c_str(),entry.second);
    }
  }
  fprintf(fp,"\nAssigned scalar I/O Intr phases (parameter counts, not measured load):\n");
  for (const auto& entry:counts)
    fprintf(fp,"  period=%d cycles  phase=%d  count=%u\n",
            entry.first.first,entry.first.second,entry.second);
  fprintf(fp,"Other/unassigned parameters: %u\n",unassigned);
  fprintf(fp,"Group -1 = automatic object grouping; '-' = not axis/slave. Offset '-' = no assigned scalar phase.\n");
}
}
#endif
