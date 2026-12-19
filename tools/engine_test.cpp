#include "../src/engine.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <iostream>
static std::string u8(const ustr& s){ std::string o; for(size_t i=0;i<s.size();i++){ unsigned c=s[i]; if(c<0x80)o+=char(c); else if(c<0x800){o+=char(0xC0|c>>6);o+=char(0x80|(c&63));} else {o+=char(0xE0|c>>12);o+=char(0x80|((c>>6)&63));o+=char(0x80|(c&63));} } return o; }
int main(int argc,char**argv){
  std::ifstream f("src/data.txt",std::ios::binary); std::stringstream ss; ss<<f.rdbuf(); std::string d=ss.str();
  KKData data; if(!data.load(d.data(),d.size())){puts("load fail");return 1;}
  KKEngine e(&data); std::string out;
  // script: plain chars typed; tokens: {S1}=shift+1, {SP},{EN},{ES},{BS},{PD},{CAS}=ctrl+alt+s,{C1},{CAPS a}
  std::string s=argv[1];
  const char* shifted=")!@#$%^&*("; 
  for(size_t i=0;i<s.size();i++){
    KKKey k; std::string name;
    if(s[i]=='{'){ size_t j=s.find('}',i); name=s.substr(i+1,j-i-1); i=j;
      if(name=="SP"){k.code=KC_SPACE;k.ch=k.base=' ';} else if(name=="EN")k.code=KC_ENTER; else if(name=="ES")k.code=KC_ESC; else if(name=="BS")k.code=KC_BACK; else if(name=="PD")k.code=KC_PGDN;
      else if(name=="CAS"){k.code=KC_CHAR;k.base='s';k.ch='s';k.ctrl=k.alt=true;} else if(name=="C1"){k.code=KC_CHAR;k.base=k.ch='1';k.ctrl=true;}
      else if(name[0]=='S'){k.code=KC_CHAR;k.shift=true;k.base=name[1]; k.ch=(name[1]>='0'&&name[1]<='9')?shifted[name[1]-'0']:(name[1]>='a'&&name[1]<='z')?name[1]-32:name[1]==','?'<':name[1]=='.'?'>':name[1]=='/'?'?':name[1]=='\''?'"':name[1];}
      else if(name[0]=='K'){k.code=KC_CHAR;k.caps=true;k.base=name[1];k.ch=name[1]-32;}
    } else { k.code=KC_CHAR; k.ch=k.base=s[i]; name=std::string(1,s[i]); }
    bool eaten=e.handleKey(k); out+=u8(e.commit);
    printf("%-4s eat=%d commit=[%s] comp=[%s] %s", name.c_str(), eaten, u8(e.commit).c_str(), u8(e.composition).c_str(), e.beep?"BEEP ":"");
    if(e.showingCandidates()){ printf("%s %zu/%zu:", e.isAssociated()?"AP":"CAND", e.pageIndex()+1, e.pageCount()); for(auto&c:e.pageItems()) printf(" %s", u8(c).c_str()); }
    puts("");
  }
  printf("OUTPUT: %s\n", out.c_str());
}
