// SPDX-License-Identifier: MIT
#pragma once
#ifdef TCNYC_NATIVE_PGO_GENERATE
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <psp2/io/stat.h>
extern "C" {
struct gcov_info;
extern const struct gcov_info* __gcov_info_start[];
extern const struct gcov_info* __gcov_info_end[];
void __gcov_info_to_gcda(const struct gcov_info*,void(*)(const char*,void*),void(*)(const void*,unsigned,void*),void*(*)(unsigned,void*),void*);
}
namespace tcnyc::vita {
struct PgoFile {
    FILE* stream=nullptr;
    bool ok=true;
    unsigned bytes=0;
    char path[512]{};
    static void filename(const char* name,void* arg){
        auto& s=*static_cast<PgoFile*>(arg);
        const char* base=std::strrchr(name,'/');
        base=base?base+1:name;
        const int n=std::snprintf(s.path,sizeof s.path,"ux0:data/TrueCrimeNYC/pgo/%s",base);
        if(n<0||unsigned(n)>=sizeof s.path){s.ok=false;return;}
        s.stream=std::fopen(s.path,"wb");
        if(!s.stream)s.ok=false;
    }
    static void write(const void* data,unsigned size,void* arg){
        auto& s=*static_cast<PgoFile*>(arg);
        if(!s.stream||std::fwrite(data,1,size,s.stream)!=size)s.ok=false;
        else s.bytes+=size;
    }
    static void* allocate(unsigned size,void*){return std::malloc(size);}
};
inline void dump_native_pgo(FILE* log){
    sceIoMkdir("ux0:data/TrueCrimeNYC/pgo",0777);
    unsigned count=0,ok=0;
    for(auto it=__gcov_info_start;it<__gcov_info_end;++it){
        PgoFile file;
        __gcov_info_to_gcda(*it,PgoFile::filename,PgoFile::write,PgoFile::allocate,&file);
        if(file.stream&&std::fclose(file.stream)!=0)file.ok=false;
        ++count;
        if(file.ok&&file.bytes)++ok;
        std::fprintf(log,"[build=B51] pgo_file=%s bytes=%u ok=%u\n",file.path,file.bytes,unsigned(file.ok&&file.bytes));
    }
    std::fprintf(log,"[build=B51] pgo_files=%u successful=%u\n",count,ok);
}
}
#endif
