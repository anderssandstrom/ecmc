// Data-driven startup hardware profile resolver; no external dependencies.
#ifndef ECMCCFG_HW_PROFILE_H
#define ECMCCFG_HW_PROFILE_H
#include <map>
#include <string>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <vector>
#include <cctype>
namespace hwProfile {
using Fields = std::map<std::string,std::string>;
inline std::string trim(const std::string& s) {
    auto b=s.find_first_not_of(" \t\r\n"); if(b==std::string::npos) return "";
    return s.substr(b,s.find_last_not_of(" \t\r\n")-b+1);
}
inline bool starts(const std::string& s,const std::string& p) { return s.compare(0,p.size(),p)==0; }
inline bool match(const std::string& s,const std::string& pattern) {
    if(pattern=="*") return true;
    if(!pattern.empty()&&pattern.back()=='*') return starts(s,pattern.substr(0,pattern.size()-1));
    return s==pattern;
}
inline std::string value(const Fields& f,const std::string& k) {
    auto i=f.find(k); return i==f.end()?"":i->second;
}
inline std::string substitute(std::string s,const Fields& context) {
    size_t pos=0;
    while((pos=s.find("@",pos))!=std::string::npos) {
        auto end=s.find("@",pos+1);
        if(end==std::string::npos) throw std::runtime_error("unclosed profile placeholder");
        auto k=s.substr(pos+1,end-pos-1); auto i=context.find(k);
        if(i==context.end()) throw std::runtime_error("unknown profile placeholder: "+k);
        s.replace(pos,end-pos+1,i->second); pos+=i->second.size();
    }
    return s;
}
inline std::string profilePath(const std::string& dir,const std::string& component,const std::string& script) {
    if(dir.empty()||component.empty()) throw std::runtime_error("missing profile directory or registered component");
    for(auto s:{script,component}) {
        if(s.empty()) continue;
        for(char c:s) if(!std::isalnum(static_cast<unsigned char>(c))&&c!='_'&&c!='-')
            throw std::runtime_error("invalid hardware descriptor");
        auto p=dir+"/hwProfile"+s+".profile"; if(std::ifstream(p)) return p;
    }
    std::ifstream index(dir+"/hwProfiles.index");
    if(!index) throw std::runtime_error("hardware profile index missing");
    std::string line, best; size_t specificity=0;
    while(std::getline(index,line)) {
        line=trim(line); if(line.empty()||line[0]=='#') continue;
        std::istringstream in(line); std::string pattern,name,extra;
        if(!(in>>pattern>>name)||in>>extra) throw std::runtime_error("invalid hardware profile index");
        for(char c:name) if(!std::isalnum(static_cast<unsigned char>(c))&&c!='_'&&c!='-')
            throw std::runtime_error("invalid profile name");
        if(match(component,pattern)) {
            size_t n=pattern.size()-(pattern.back()=='*'?1:0);
            if(!best.empty()&&n==specificity&&name!=best) throw std::runtime_error("ambiguous hardware profile");
            if(best.empty()||n>specificity) {best=name;specificity=n;}
        }
    }
    if(best.empty()) throw std::runtime_error("no hardware profile for "+component);
    auto p=dir+"/hwProfile"+best+".profile";
    if(!std::ifstream(p)) throw std::runtime_error("missing installed hardware profile: "+p);
    return p;
}
inline Fields resolve(const std::string& dir,const std::string& component,const std::string& script,
                      int master,int slave,int channel,const std::string& part,
                      const std::string& mode,const std::string& feedback,bool indexHome,const Fields& caps) {
    if(master<0||slave<0||channel<1) throw std::runtime_error("invalid hardware selector");
    bool opt=script.find("OPT")!=std::string::npos;
    std::string variant=script.find("CSP")!=std::string::npos?"CSP":"CSV";
    if(opt) {
        auto m=value(caps,"MODE");
        if(m!="0"&&m!="1") throw std::runtime_error("unsupported or missing OPT channel mode");
        variant=m=="0"?"CSV":"CSP";
    }
    if(part=="drive"&&(mode!=variant||script.find("POSIF")!=std::string::npos||script.find("CST")!=std::string::npos))
        throw std::runtime_error("drive hardware/mode mismatch: "+script+" / "+mode);
    Fields context=caps;
    context["component"]=component;context["script"]=script;context["part"]=part;context["mode"]=variant;
    context["feedback"]=feedback;context["indexHome"]=indexHome?"1":"0";context["opt"]=opt?"1":"0";
    context["channel"]=std::to_string(channel);context["ch"]=(channel<10?"0":"")+std::to_string(channel);
    context["p"]="ec"+std::to_string(master)+".s"+std::to_string(slave)+".";
    std::ifstream in(profilePath(dir,component,script));
    if(!in) throw std::runtime_error("cannot open hardware profile");
    Fields result; std::string line; bool active=true; bool supported=false;
    while(std::getline(in,line)) {
        line=trim(line);if(line.empty()||line[0]=='#') continue;
        if(line.front()=='['&&line.back()==']') {
            active=true;std::istringstream conditions(line.substr(1,line.size()-2));std::string term;
            while(conditions>>term) {
                auto p=term.find('=');if(p==std::string::npos||p==0) throw std::runtime_error("invalid profile condition");
                bool negate=p>0&&term[p-1]=='!';auto key=term.substr(0,p-(negate?1:0));
                auto actual=value(context,key);bool ok=match(actual,term.substr(p+1));
                if(negate?ok:!ok) active=false;
            }
            continue;
        }
        auto p=line.find('=');if(p==std::string::npos||p==0) throw std::runtime_error("invalid profile field");
        auto key=trim(line.substr(0,p)), val=trim(line.substr(p+1));
        if(!active) continue;
        if(key=="reject") throw std::runtime_error(val);
        if(key=="channels") {
            if(channel>std::stoi(val)) throw std::runtime_error("unsupported channel");
        } else if(key=="supported") { supported=val=="1"; }
        else result[key]=substitute(val,context);
    }
    if(!supported||result.empty()) throw std::runtime_error("no "+part+" mapping for "+component);
    return result;
}
}
#endif
