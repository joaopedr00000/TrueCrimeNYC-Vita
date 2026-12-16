// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <algorithm>
#include <vector>
#include <cstdio>
#include <cstring>
#include <string>
#include <cstdint>
#include <cerrno>
#include <memory>
#include <new>
#ifdef __vita__
#include <psp2/io/stat.h>
#include <psp2/appmgr.h>
#include <psp2/io/dirent.h>
#else
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#endif
namespace tcnyc::vita {
class BootFiles {
    struct File {std::vector<std::string> entries;bool listed=false;FILE* fp=nullptr;std::string path;uint64_t size=0,pos=0;bool format_handle=false,used=false,dir=false,writable=false,readable=false,append_only=false,partition=false,raw_cache=false;};
    std::array<File,64> files_{};
    std::string root_;
    // Isolate guest destinations from the memory card driver. A large read
    // can start at a non-sector-aligned address inside the audio arena.
    alignas(16) std::array<uint8_t,65536> transfer_{};
    // Exact immutable reads only. Never cache writes, saves or cache partitions.
    struct Block {
        std::unique_ptr<uint8_t[]> bytes;
        std::string path;
        uint64_t offset=0;
        uint32_t used=0,stamp=0;
    };
    static constexpr uint32_t block_size=65536;
    std::array<Block,192> blocks_{};
    uint32_t clock_=0,hits_=0,misses_=0,capacity_=192,allocated_=0;
    Block* locate(const File& f,uint64_t offset,uint32_t n){
        if(!capacity_||f.partition||f.raw_cache||f.writable||!n||n>block_size||offset>=f.size)return nullptr;
        Block* oldest=&blocks_[0];
        for(unsigned i=0;i<allocated_;++i){
            auto& b=blocks_[i];
            if(b.offset==offset&&b.path==f.path&&b.used>=std::min<uint64_t>(n,f.size-offset)){
                ++hits_;b.stamp=++clock_;return &b;
            }
            if(b.stamp<oldest->stamp)oldest=&b;
        }
        ++misses_;
        if(allocated_<capacity_){
            auto& b=blocks_[allocated_];
            b.bytes.reset(new(std::nothrow) uint8_t[block_size]);
            if(b.bytes){++allocated_;oldest=&b;}
            else capacity_=allocated_;
        }
        if(!allocated_)return nullptr;
        oldest->used=0;oldest->stamp=++clock_;oldest->offset=offset;
        try{oldest->path=f.path;}catch(const std::bad_alloc&){return nullptr;}
        return oldest;
    }
    struct Link {std::string name,target;};
    std::array<Link,32> links_{};
    std::array<std::string,32> link_handles_{};
    static constexpr uint32_t link_base=0x5000;
    static std::string normalize(std::string s){
        for(auto& c:s)if(c=='\\')c='/';
        if(s.rfind("/?" "?/",0)==0)s.erase(0,4);
        while(s.size()>1&&s.back()=='/')s.pop_back();
        return s;
    }
    bool expand_links(std::string& path){
        for(unsigned depth=0;depth<32;++depth){
            const auto u=upper(path);const Link* best=nullptr;
            for(const auto& l:links_){
                if(l.name.empty()||u.compare(0,l.name.size(),l.name)!=0)continue;
                if(u.size()!=l.name.size()&&u[l.name.size()]!='/')continue;
                if(!best||l.name.size()>best->name.size())best=&l;
            }
            if(!best)return true;
            path=best->target+path.substr(best->name.size());
        }
        return false;
    }
    static constexpr uint32_t handle_base=0x4000;
    static std::string upper(std::string s){for(auto& c:s)if(c>='a'&&c<='z')c=char(c-32);return s;}
    static bool stat_path(const std::string& p,uint64_t& size,bool& dir){
#ifdef __vita__
        SceIoStat st{};if(sceIoGetstat(p.c_str(),&st)<0)return false;
        size=static_cast<uint64_t>(st.st_size);dir=SCE_S_ISDIR(st.st_mode);
#else
        struct stat st{};if(lstat(p.c_str(),&st)||S_ISLNK(st.st_mode))return false;
        size=static_cast<uint64_t>(st.st_size);dir=S_ISDIR(st.st_mode);
#endif
        return true;
    }
    static bool ensure_dir(const std::string& path){
        uint64_t size=0;bool dir=false;
        if(stat_path(path,size,dir))return dir;
#ifdef __vita__
        sceIoMkdir(path.c_str(),0777);
#else
        mkdir(path.c_str(),0700);
#endif
        return stat_path(path,size,dir)&&dir;
    }
    static bool list(const std::string& parent,std::vector<std::string>& names){
        names.clear();
        auto add=[&](const char* name){
            if(std::strcmp(name,".")&&std::strcmp(name,".."))names.emplace_back(name);
        };
#ifdef __vita__
        SceUID fd=sceIoDopen(parent.c_str());if(fd<0)return false;
        SceIoDirent ent{};int rc=0;
        while((rc=sceIoDread(fd,&ent))>0){add(ent.d_name);ent={};}
        sceIoDclose(fd);
        if(rc<0)return false;
#else
        DIR* fd=opendir(parent.c_str());if(!fd)return false;
        errno=0;
        while(auto* e=readdir(fd))add(e->d_name);
        const int rc=errno;closedir(fd);
        if(rc)return false;
#endif
        return true;
    }
    // Keep one immutable disc directory indexed. Missing optional files and
    // case mismatches otherwise repeatedly scan thousands of sound entries.
    std::string indexed_;
    std::vector<std::string> names_;
    std::string match(const std::string& parent,const std::string& name,bool disc){
        uint64_t size=0;bool dir=false;
        const auto exact=parent+"/"+name;if(stat_path(exact,size,dir))return exact;
        const auto wanted=upper(name);
        std::vector<std::string> local;
        auto& names=disc?names_:local;
        if(!disc||parent!=indexed_){
            if(disc)indexed_.clear();
            if(!list(parent,names))return {};
            if(disc)indexed_=parent;
        }
        for(const auto& n:names)if(upper(n)==wanted){
            const auto path=parent+"/"+n;
            if(stat_path(path,size,dir))return path;
        }
        return {};
    }
    static bool matches(const std::string& mask,const std::string& name){
        size_t i=0,j=0,last=std::string::npos,retry=0;
        while(i<name.size()){
            if(j<mask.size()&&(mask[j]=='?'||mask[j]==name[i])){++i;++j;}
            else if(j<mask.size()&&mask[j]=='*'){last=j++;retry=i;}
            else if(last!=std::string::npos){j=last+1;i=++retry;}
            else return false;
        }
        while(j<mask.size()&&mask[j]=='*')++j;
        return j==mask.size();
    }
    File* file(uint32_t h){if(h<handle_base||(h-handle_base)%4)return nullptr;const auto i=(h-handle_base)/4;return i<files_.size()&&files_[i].used?&files_[i]:nullptr;}
public:
    void release_cache(){
        for(auto& b:blocks_)b=Block{};
        allocated_=capacity_=0;
    }
    void trim_cache(uint32_t keep){
        keep=std::min<uint32_t>(keep,blocks_.size());
        while(allocated_>keep)blocks_[--allocated_]=Block{};
        capacity_=std::min(capacity_,keep);
    }
    uint32_t cached_bytes()const{return allocated_*block_size;}
    uint32_t hits()const{return hits_;}
    uint32_t misses()const{return misses_;}
    static bool is_mission(const std::string& resolved){
        const auto path=upper(normalize(resolved));
        const auto pos=path.rfind("/MISSIONS/");
        if(pos==std::string::npos||path.size()<4||path.compare(path.size()-4,4,".EXM"))return false;
        const auto file=path.substr(pos+10);
        return file!="MISION0.EXM"&&file!="GLOBAL.EXM";
    }
    const char* basename_for(uint32_t h){
        auto* f=file(h);
        if(!f)return "?";
        const auto name=f->path.find_last_of('/');
        return f->path.c_str()+(name==std::string::npos?0:name+1);
    }
    bool valid(uint32_t h){return file(h)!=nullptr;}
    bool format_handle(uint32_t h){auto* f=file(h);return f&&f->format_handle;}
    ~BootFiles(){for(auto& f:files_)if(f.fp)std::fclose(f.fp);}
    void root_from_xbe(const char* xbe){root_=xbe;auto p=root_.find_last_of("/\\");root_=p==std::string::npos?".":root_.substr(0,p);}
    void mount_partitions(){
        const auto p=root_+"/partitions";
#ifdef __vita__
        sceIoMkdir(p.c_str(),0777);
        for(char drive:std::string("ECXYZ"))sceIoMkdir((p+"/"+drive).c_str(),0777);
#else
        mkdir(p.c_str(),0700);
        for(char drive:std::string("ECXYZ"))mkdir((p+"/"+drive).c_str(),0700);
#endif
    }
    uint32_t volume(uint32_t h,uint32_t cls,uint8_t* out,uint32_t len,uint32_t& done){
        done=0;auto* f=file(h);if(!f)return 0xc0000008u;
        const uint32_t need=cls==3?24:cls==7?32:cls==5?16:0;
        if(!need)return 0xc000000du;
        if(len<need)return 0xc0000023u;
        uint64_t total=0,free=0;
        if(cls==3||cls==7){
#ifdef __vita__
            if(sceAppMgrGetDevInfo("ux0:",&total,&free)<0)return 0xc0000185u;
#else
            struct statvfs s{};if(statvfs(f->path.c_str(),&s))return 0xc0000185u;
            total=uint64_t(s.f_blocks)*s.f_frsize;free=uint64_t(s.f_bavail)*s.f_frsize;
#endif
        }
        std::memset(out,0,need);
        auto w32=[&](size_t p,uint32_t v){std::memcpy(out+p,&v,4);};
        auto w64=[&](size_t p,uint64_t v){std::memcpy(out+p,&v,8);};
        // Virtual FATX-compatible geometry, capacity sourced from host device.
        if(cls==3||cls==7){
            w64(0,total/16384);w64(8,free/16384);
            if(cls==7)w64(16,free/16384);
            w32(cls==3?16:24,32);w32(cls==3?20:28,512);
        }else{w32(4,42);w32(8,4);std::memcpy(out+12,"FATX",4);}
        done=need;return 0;
    }
    uint32_t create_link(std::string name,std::string target){
        name=upper(normalize(name));target=normalize(target);
        if(name.empty()||target.empty()||name.size()>256||target.size()>1024)return 0xc000000du;
        if(name.find('\0')!=std::string::npos||target.find('\0')!=std::string::npos)return 0xc0000033u;
        Link* slot=nullptr;
        for(auto& l:links_){if(l.name==name){slot=&l;break;}if(l.name.empty()&&!slot)slot=&l;}
        if(!slot)return 0xc0000017u;
        // Store a guest namespace mapping, never a host symlink. Open still
        // validates every path component against the sandbox.
        const Link old=*slot;*slot={name,target};
        std::string probe=name;
        if(!expand_links(probe)){*slot=old;return 0xc0000033u;}
        return 0;
    }
    uint32_t delete_link(std::string name){
        name=upper(normalize(name));
        for(auto& l:links_)if(!l.name.empty()&&l.name==name){l=Link{};return 0;}
        return 0xc0000034u;
    }
    uint32_t open_link(std::string name,uint32_t& handle){
        name=upper(normalize(name));
        for(const auto& l:links_)if(!l.name.empty()&&l.name==name){
            for(size_t i=0;i<link_handles_.size();++i)if(link_handles_[i].empty()){
                link_handles_[i]=l.target;
                for(auto& ch:link_handles_[i])if(ch=='/')ch='\\';
                handle=link_base+uint32_t(i)*4;return 0;
            }
            return 0xc0000017u;
        }
        return 0xc0000034u;
    }
    const std::string* link_target(uint32_t h)const{
        if(h<link_base||(h-link_base)%4)return nullptr;
        const auto i=(h-link_base)/4;
        return i<link_handles_.size()&&!link_handles_[i].empty()?&link_handles_[i]:nullptr;
    }
    bool close(uint32_t h){
        if(link_target(h)){link_handles_[(h-link_base)/4].clear();return true;}
auto* f=file(h);if(!f)return false;if(f->fp)std::fclose(f->fp);*f=File{};return true;}
    // Disc is read-only; file writes confined to sandboxed partition handles. Never map a guest
    // path to a raw Vita device or arbitrary host path.
    uint32_t open(std::string name,uint32_t root_handle,uint32_t access,uint32_t options,uint32_t disposition,uint32_t& handle,std::string& resolved,bool& created){
        created=false;
        for(auto& c:name)if(c=='\\')c='/';
        auto up=upper(name);std::string current,rest;
        // Fully qualified guest device/drive paths do not depend on a file handle.
        const auto absolute=upper(normalize(name));
        if((absolute.size()>=2&&absolute[1]==':')||absolute.rfind("/DEVICE/",0)==0)root_handle=0;
        // The DOS devices namespace handle is not an open file. A bare
        // save name before the save directory is created has no drive.
        if(root_handle==0xfffffffdu)return 0xc0000034u;
        if(root_handle){
            auto* f=file(root_handle);if(!f||!f->dir)return 0xc0000008u;
            current=f->path;rest=name;
        }else{
            name=normalize(name);if(!expand_links(name))return 0xc0000033u;up=upper(name);
            if(up=="/DEVICE/HARDDISK0/PARTITION0"){
                // XAPI's cache-partition allocation table lives at sector 4.
                // Only a private 4 KiB backing file, never a physical device.
                if(disposition!=1||(options&0x1001u))return 0xc000000du;
                const std::string path=root_+"/partitions/cache-table.bin";
                uint64_t size=0;bool dir=false;
                const bool exists=stat_path(path,size,dir);
#ifndef __vita__
                struct stat st{};if(!exists&&lstat(path.c_str(),&st)==0)return 0xc0000022u;
#endif
                if(exists&&(dir||size!=4096))return 0xc000000du;
                for(size_t i=0;i<files_.size();++i){
                    auto& f=files_[i];if(f.used)continue;
                    const bool wr=(access&(0x40000000u|0x10000000u|2u))!=0;
                    const bool rd=(access&(0x80000000u|0x10000000u|1u))!=0;
                    FILE* fp=std::fopen(path.c_str(),exists?(wr?"r+b":"rb"):"w+b");
                    if(!fp)return 0xc0000022u;
                    if(!exists){
                        std::array<uint8_t,4096> zeros{};
                        if(std::fwrite(zeros.data(),1,zeros.size(),fp)!=zeros.size()||std::fflush(fp)!=0){
                            std::fclose(fp);return 0xc000007fu;
                        }
                    }
                    f.fp=fp;f.path=path;f.size=4096;f.used=true;f.raw_cache=true;
                    f.readable=rd;f.writable=wr;f.pos=0;resolved=path;
                    handle=handle_base+uint32_t(i)*4;return 0;
                }
                return 0xc0000017u;
            }
            if(up.rfind("D:",0)==0){current=root_;rest=name.substr(2);}
            else if(up=="/DEVICE/CDROM0"||up.rfind("/DEVICE/CDROM0/",0)==0){current=root_;rest=name.substr(14);}
            else{
                const std::string prefix="/DEVICE/HARDDISK0/PARTITION";
                if(up.rfind(prefix,0)!=0||up.size()<=prefix.size())return 0xc000003au;
                const auto n=up[prefix.size()];
                if(n<'1'||n>'5'||(up.size()>prefix.size()+1&&up[prefix.size()+1]!='/'))return 0xc000003au;
                current=root_+"/partitions/"+std::string(1,"ECXYZ"[n-'1']);rest=name.substr(prefix.size()+1);
            }
        }
        // XAPI opens a cache volume without a trailing slash for its first
        // FATX format. Only the metadata sectors go to a bounded private file.
        // The mounted directory, saves and the actual device are never formatted.
        const bool format=rest.empty()&&up.size()==sizeof("/DEVICE/HARDDISK0/PARTITION3")-1&&
            up.rfind("/DEVICE/HARDDISK0/PARTITION",0)==0&&up.back()>='3'&&up.back()<='5'&&
            options==0x18&&access==0x100003&&disposition==1;
        if(format){
            current+=".fatx";
            uint64_t bytes=0;bool dir=false;
            if(!stat_path(current,bytes,dir)){
#ifndef __vita__
                struct stat st{};if(lstat(current.c_str(),&st)==0)return 0xc0000022u;
#endif
                auto* fp=std::fopen(current.c_str(),"wb");if(!fp)return 0xc0000022u;
                std::fclose(fp);
            }else if(dir||bytes>1024*1024)return 0xc000000du;
        }
        const auto partition_prefix=root_+"/partitions/";
        // Root handles carry the original mount's authority. A disc path
        // named "partitions" must never grant writable partition access.
        const bool partition=root_handle?file(root_handle)->partition:
            up.rfind("/DEVICE/HARDDISK0/PARTITION",0)==0;
        const bool want_dir=(options&1u)!=0;
        const bool write_access=(access&(0x40000000u|0x10000000u|2u|4u))!=0;
        const bool read_access=(access&(0x80000000u|0x10000000u|1u))!=0;
        const bool append_only=(access&4u)&&!(access&(0x40000000u|0x10000000u|2u));
        const bool can_create=partition&&(disposition==0||disposition==2||disposition==3||disposition==5);
        if(disposition>5||(options&0x1000u)||(!partition&&(write_access||(disposition!=1&&disposition!=3))))return 0xc0000022u;
        if(partition&&current.compare(0,partition_prefix.size(),partition_prefix)!=0)return 0xc0000022u;
        size_t pos=0;bool missing=false;
        while(pos<rest.size()){
            auto end=rest.find('/',pos);if(end==std::string::npos)end=rest.size();
            auto part=rest.substr(pos,end-pos);pos=end+1;if(part.empty()||part==".")continue;
            if(part==".."||part.find(':')!=std::string::npos||part.find('\0')!=std::string::npos)return 0xc0000033u;
            auto next=match(current,part,!partition);
            if(next.empty()){
                resolved=current+"/"+part;
                if(!can_create||pos<rest.size()||(!want_dir&&!write_access))return 0xc0000034u;
#ifndef __vita__
                struct stat st{};if(lstat(resolved.c_str(),&st)==0)return 0xc0000022u;
#endif
                next=resolved;missing=true;
            }
            current=std::move(next);
        }
        resolved=current;
        uint64_t size=0;bool dir=false;
        if(!missing&&!stat_path(current,size,dir))return 0xc0000034u;
        if(!missing&&disposition==2)return 0xc0000035u;
        if(!missing&&want_dir&&!dir)return 0xc0000103u;
        if((options&0x40u)&&dir)return 0xc00000bau;
        for(size_t i=0;i<files_.size();++i){
            auto& f=files_[i];if(f.used)continue;
            if(missing&&want_dir){if(!ensure_dir(current))return 0xc0000022u;dir=true;}
            const bool truncate=!dir&&(disposition==0||disposition==4||disposition==5);
            if(truncate&&!write_access)return 0xc0000022u;
            FILE* fp=dir?nullptr:std::fopen(current.c_str(),missing||truncate?"w+b":write_access?"r+b":"rb");
            if(!dir&&!fp)return 0xc0000022u;
            created=missing;
            f.path=current;f.size=truncate||missing?0:size;f.fp=fp;f.dir=dir;f.used=true;f.pos=0;
            f.format_handle=format;f.partition=partition;f.writable=partition&&write_access&&!dir;f.readable=read_access;f.append_only=append_only;
            handle=handle_base+uint32_t(i)*4;return 0;
        }
        return 0xc0000017u;
    }
    uint32_t directory(uint32_t h,const std::string& mask,bool restart,uint8_t* dst,uint32_t len,uint32_t& done){
        done=0;
        auto* f=file(h);
        if(!f||!f->dir)return 0xc0000008u;
        auto& names=f->entries;
        if(restart||!f->listed){
            f->listed=false;
            if(!list(f->path,names))return 0xc0000185u;
            const auto pat=upper(mask);
            names.erase(std::remove_if(names.begin(),names.end(),[&](const std::string& n){
                return !matches(pat,upper(n));
            }),names.end());
            std::sort(names.begin(),names.end());
            f->pos=0;f->listed=true;
        }
        while(f->pos<names.size()){
            const auto& n=names[f->pos];
            uint64_t bytes=0;bool dir=false;
            if(!stat_path(f->path+"/"+n,bytes,dir)){++f->pos;continue;}
            const uint32_t count=uint32_t(n.size()),attr=dir?0x10:0x80;
            if(len<64+count)return 0xc0000023u;
            const uint64_t alloc=(bytes+4095)&~4095ull;
            std::memset(dst,0,64);
            std::memcpy(dst+40,&bytes,8);std::memcpy(dst+48,&alloc,8);
            std::memcpy(dst+56,&attr,4);std::memcpy(dst+60,&count,4);
            std::memcpy(dst+64,n.data(),count);
            done=64+count;++f->pos;return 0;
        }
        return f->pos?0x80000006u:0xc000000fu;
    }
    uint32_t write_file(uint32_t h,const uint8_t* src,uint32_t bytes,bool explicit_offset,uint64_t offset,uint32_t& done){
        done=0;auto* f=file(h);if(!f||!f->fp)return 0xc0000008u;
        if(!f->writable)return 0xc0000022u;
        if(f->append_only||(explicit_offset&&offset==UINT64_MAX))offset=f->size;
        else if(!explicit_offset||offset==UINT64_MAX-1)offset=f->pos;
        if(f->raw_cache&&(offset>4096||bytes>4096-offset))return 0xc000000du;
        if(f->format_handle&&(offset>1024*1024||bytes>1024*1024-offset))return 0xc000000du;
        if(offset>0x7fffffffull||bytes>0x7fffffffull-offset)return 0xc000000du;
        if(std::fseek(f->fp,static_cast<long>(offset),SEEK_SET))return 0xc0000185u;
        std::clearerr(f->fp);
        if(bytes)done=static_cast<uint32_t>(std::fwrite(src,1,bytes,f->fp));
        f->pos=offset+done;if(f->pos>f->size)f->size=f->pos;
        if(done!=bytes||std::fflush(f->fp)!=0)return 0xc000007fu;
        return 0;
    }
    uint32_t device_control(uint32_t h,uint32_t code,uint8_t* out,uint32_t len,uint32_t& done){
        done=0;auto* f=file(h);if(!f)return 0xc0000008u;
        if(!f->partition&&!f->raw_cache)return 0xc0000010u;
        if(code==0x74004u&&f->format_handle){
            if(len<32||!out)return 0xc0000023u;
            std::memset(out,0,32);
            const uint64_t bytes=768ull*1024*1024;
            std::memcpy(out+8,&bytes,8);out[20]=1;out[26]=1;
            done=32;return 0;
        }
        if(code!=0x70000u)return 0xc0000010u;
        if(len<24||!out)return 0xc0000023u;
        // Geometry of the virtual cache disk, not the Vita storage hardware.
        // Fixed logical cache partition: 768 MiB, 512-byte sectors.
        // File/directory data remains in the sandbox's normal filesystem.
        const uint64_t cylinders=1536;const uint32_t media=12,tracks=32,sectors=32,sector_size=512;
        std::memset(out,0,24);
        std::memcpy(out,&cylinders,8);std::memcpy(out+8,&media,4);
        std::memcpy(out+12,&tracks,4);std::memcpy(out+16,&sectors,4);
        std::memcpy(out+20,&sector_size,4);done=24;return 0;
    }
    uint32_t flush(uint32_t h){
        auto* f=file(h);if(!f)return 0xc0000008u;
        return f->fp&&f->writable&&std::fflush(f->fp)!=0?0xc000007fu:0;
    }
    uint32_t set_position(uint32_t h,uint64_t pos){
        auto* f=file(h);if(!f||!f->fp)return 0xc0000008u;
        if(pos>0x7fffffffull)return 0xc000000du;
        f->pos=pos;return 0;
    }
    uint32_t read(uint32_t h,uint8_t* dst,uint32_t bytes,bool explicit_offset,uint64_t offset,uint32_t& done){
        done=0;auto* f=file(h);if(!f||!f->fp)return 0xc0000008u;
        if(!f->readable)return 0xc0000022u;
        if(!explicit_offset||offset==UINT64_MAX-1)offset=f->pos;
        if(f->raw_cache&&(offset>4096||bytes>4096-offset))return 0xc000000du;
        if(offset>0x7fffffffull)return 0xc000000du; // bounded stdio seek on ARM
        auto* cache=locate(*f,offset,bytes);
        if(cache&&cache->used){
            done=std::min(bytes,cache->used);
            std::memcpy(dst,cache->bytes.get(),done);
            f->pos=offset+done;return 0;
        }
        if(std::fseek(f->fp,static_cast<long>(offset),SEEK_SET))return 0xc0000185u;
        std::clearerr(f->fp);
        // Cacheable reads fit one block. Read into owned staging once instead
        // of copying guest -> cache after the driver -> staging -> guest path.
        if(cache){
            done=uint32_t(std::fread(cache->bytes.get(),1,bytes,f->fp));
            if(done)std::memcpy(dst,cache->bytes.get(),done);
            f->pos=offset+done;
            if(std::ferror(f->fp))return 0xc0000185u;
            cache->used=done;
            return bytes&&!done?0xc0000011u:0;
        }
        // Preserve the original short-read and EOF semantics for XAPI.
        while(done<bytes){
            const uint32_t n=std::min<uint32_t>(bytes-done,transfer_.size());
            const uint32_t got=uint32_t(std::fread(transfer_.data(),1,n,f->fp));
            if(got)std::memcpy(dst+done,transfer_.data(),got);
            done+=got;
            if(got<n)break;
        }
        f->pos=offset+done;
        if(std::ferror(f->fp))return 0xc0000185u;
        return bytes&&!done?0xc0000011u:0;
    }
    uint32_t info(uint32_t h,uint32_t cls,uint8_t* out,uint32_t len,uint32_t& done){
        done=0;auto* f=file(h);if(!f)return 0xc0000008u;
        const uint32_t need=cls==5?24:cls==14?8:cls==4?40:cls==34?56:0;
        if(!need)return 0xc000000du;
        if(len<need)return 0xc0000023u;
        std::memset(out,0,need);
        auto w32=[&](size_t p,uint32_t v){std::memcpy(out+p,&v,4);};
        auto w64=[&](size_t p,uint64_t v){std::memcpy(out+p,&v,8);};
        if(cls==5){w64(0,(f->size+4095)&~4095ull);w64(8,f->size);w32(16,1);out[21]=f->dir;}
        else if(cls==14)w64(0,f->pos);
        else if(cls==34){w64(32,(f->size+4095)&~4095ull);w64(40,f->size);w32(48,f->dir?0x10:0x80);}
        else w32(32,f->dir?0x10:0x80);
        done=need;return 0;
    }
};
}
