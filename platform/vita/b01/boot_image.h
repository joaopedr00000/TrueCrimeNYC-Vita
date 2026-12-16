// SPDX-License-Identifier: MIT
#pragma once
#include "cpu/vita_guest_memory.h"
#include "xbe/xbe.h"
#include <cstdio>
#include <vector>
#include <string>
namespace tcnyc::vita {
class BootImage {
    std::vector<uint8_t*> pages_;
    vita_guest::PageTable table_{nullptr};
    std::vector<uint8_t> image_,stack_,kernel_,original_;
    struct Section {uint32_t header,va,vsize,raw,rsize,refs;};
    std::vector<Section> sections_;
    Section* section(uint32_t header){
        for(auto& s:sections_)if(s.header==header)return &s;
        return nullptr;
    }
    void write_refs(Section& s){std::memcpy(table_.span(s.header+0x18,4),&s.refs,4);}
    static constexpr uint32_t stack_va=0xd0001000;
    static uint8_t* aligned(std::vector<uint8_t>& b) {
        return reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(b.data())+4095u)&~uintptr_t(4095u));
    }
public:
    uint32_t entry=0, stack_top=0, title=0, preload_count=0, import_count=0;
    BootImage()=default;
    BootImage(const BootImage&)=delete;
    BootImage& operator=(const BootImage&)=delete;
    uint8_t* base(){return reinterpret_cast<uint8_t*>(&table_);}
    vita_guest::PageTable& table(){return table_;}
    // The image arena already maps the complete XBE, including shared pages.
    // Load only the requested byte range, retaining other sections on shared
    // pages. This is resident backing, not demand-paged executable protection.
    uint32_t section_change(uint32_t header,bool load,FILE* log){
        auto* s=section(header);
        if(!s)return 0xc000000du;
        if(load){
            if(s->refs==0xffffffffu)return 0xc000000du;
            if(!s->refs){
                auto* dst=table_.span(s->va,s->vsize);
                if(!dst||s->rsize>s->vsize||uint64_t(s->raw)+s->rsize>original_.size())return 0xc000000du;
                std::memset(dst,0,s->vsize);
                if(s->rsize)std::memcpy(dst,original_.data()+s->raw,s->rsize);
            }
            ++s->refs;
        }else{
            if(!s->refs)return 0xc000000du;
            // Retain the virtual arena; clear an unloaded range on final
            // reference only. The next load restores the original bytes.
            --s->refs;
            if(!s->refs)std::memset(table_.span(s->va,s->vsize),0,s->vsize);
        }
        write_refs(*s);
        std::fprintf(log,"[bound=unknown] xbe_section op=%s header=%08x va=%08x bytes=%u refs=%u\n",load?"load":"unload",s->header,s->va,s->vsize,s->refs);std::fflush(log);
        return 0;
    }
    // Single-use boot loader. It maps the image and startup stack only;
    // the guest heap, TLS, kernel data, non-preload sections and imports
    // still require their complete kernel implementation.
    bool load(const char* path,std::string& error){
        if(table_.pages){error="loader already initialized";return false;}
        FILE* f=std::fopen(path,"rb");
        if(!f){error="cannot open XBE";return false;}
        if(std::fseek(f,0,SEEK_END)!=0){std::fclose(f);error="seek failed";return false;}
        const long n=std::ftell(f);
        if(n<0x180||n>16*1024*1024||std::fseek(f,0,SEEK_SET)!=0){
            std::fclose(f);error="invalid XBE file length";return false;
        }
        std::vector<uint8_t> data(static_cast<size_t>(n));
        const auto got=std::fread(data.data(),1,data.size(),f);
        std::fclose(f);
        if(got!=data.size()){error="short XBE read";return false;}
        xbe::Image img;
        if(!img.Parse(std::move(data),error))return false;
        if(img.title_id!=0x41560045u||img.entry!=0x263bc5u||img.base!=0x10000u||
           img.kernel_thunk!=0x2d28c0u||img.debug||img.image_size>16*1024*1024){
            error="unexpected NTSC XBE layout";return false;
        }
        const uint32_t image_bytes=(img.image_size+4095u)&~4095u;
        const uint32_t stack_bytes=(std::max(img.stack_commit,0x10000u)+4095u)&~4095u;
        if(!stack_bytes||stack_bytes>2*1024*1024){error="stack exceeds boot budget";return false;}
        pages_.assign(vita_guest::PageTable::page_count,nullptr);table_.pages=pages_.data();
        image_.resize(image_bytes+4095u);stack_.resize(stack_bytes+4095u);
        if(!table_.map(img.base,aligned(image_),image_bytes)||
           !table_.map(stack_va,aligned(stack_),stack_bytes)){
            error="failed to map image or startup stack";return false;
        }
        std::memcpy(table_.span(img.base,img.header_size),img.file.data(),img.header_size);
        const uint32_t sec_hdr=img.U32(0x120);
        for(size_t i=0;i<img.sections.size();++i){
            const auto& s=img.sections[i];
            const uint32_t header=sec_hdr+uint32_t(i)*56;
            if(!table_.span(header,56)||!s.vsize||!table_.span(s.va,s.vsize)||s.rsize>s.vsize||uint64_t(s.raw)+s.rsize>img.file.size()){error="invalid section mapping";return false;}
            for(const auto& old:sections_)if(uint64_t(s.va)<uint64_t(old.va)+old.vsize&&uint64_t(old.va)<uint64_t(s.va)+s.vsize){error="overlapping section ranges";return false;}
            sections_.push_back({header,s.va,s.vsize,s.raw,s.rsize,(s.flags&xbe::kPreload)?1u:0u});
            if(!(s.flags&xbe::kPreload))continue;
            if(s.rsize){
                auto* dst=table_.span(s.va,s.rsize);
                if(!dst){error="section outside mapping";return false;}
                std::memcpy(dst,img.file.data()+s.raw,s.rsize);
            }
            uint32_t one=1;
            auto* ref=table_.span(sec_hdr+uint32_t(i)*56+0x18,4);
            if(!ref){error="section reference outside header";return false;}
            std::memcpy(ref,&one,4);++preload_count;
        }
        // Reserved guest kernel data region, with upstream alias semantics.
        constexpr uint32_t kernel_bytes=1024*1024;
        kernel_.resize(kernel_bytes+4095u);auto* kd=aligned(kernel_);
        if(!table_.map(0x80000000u,kd,kernel_bytes)||!table_.map(0xf0000000u,kd,kernel_bytes)){error="kernel data mapping failed";return false;}
        auto wr=[&](uint32_t a,uint32_t v){std::memcpy(kd+a,&v,4);};
        // These describe the expected guest platform, not the host Vita.
        wr(0x100,0x20);kd[0x104]=0xd3;kd[0x105]=0xb1;
        wr(0x110,1);wr(0x114,0x000116ceu);
        wr(0x120,0);wr(0x124,1);wr(0x128,10000);wr(0x12c,3);
        const char name[]="\\Device\\CdRom0\\default.xbe";
        uint16_t len=sizeof(name)-1,cap=sizeof(name);
        std::memcpy(kd+0x140,&len,2);std::memcpy(kd+0x142,&cap,2);wr(0x144,0x80000148u);std::memcpy(kd+0x148,name,sizeof(name));
        // IdexChannelObject.DeviceQueue is empty: reads complete inline.
        // A queued completion APC is not a pending IRP on this device list.
        wr(0x828,0x80000828u);wr(0x82c,0x80000828u);
        // Validate and count the original imports. Do NOT bind all unknown
        // ordinals as functions: data imports require separate kernel data.
        bool end=false;
        for(uint32_t i=0;i<400;++i){
            auto* p=table_.span(img.kernel_thunk+i*4,4);
            if(!p)break;
            uint32_t v=0;std::memcpy(&v,p,4);
            if(!v){end=true;break;}
            if(!(v&0x80000000u)||(v&0x7fffffffu)>=400){error="invalid kernel ordinal";return false;}
            const uint32_t ord=v&0x7fffffffu;
            uint32_t value=0;
            switch(ord){
                case 322:value=0x80000100u;break;case 324:value=0x80000110u;break;
                case 164:value=0x80000120u;break;case 89:value=0x80000124u;break;
                case 157:value=0x80000128u;break;case 40:value=0x8000012cu;break;case 326:value=0x80000140u;break;
                // Unsupported data exports, especially keys, stay unbound.
                case 156:value=0x80000380u;break;
                case 16:value=0x80000400u;break;
                case 71:value=0x80000420u;break;
                case 259:value=0x80000440u;break;
                case 357:value=0x80000800u;break;
                case 41:case 42:case 356:case 323:case 325:case 353:case 354:case 355:
                case 22:case 30:case 31:case 64:case 70:case 240:case 249:
                case 88:case 120:case 154:case 321:break;
                default:value=0xfe000000u+ord*4;break;
            }
            if(value)std::memcpy(p,&value,4);
            ++import_count;
        }
        if(!end){error="unterminated kernel imports";return false;}
        title=img.title_id;entry=img.entry;stack_top=stack_va+stack_bytes;
        original_=std::move(img.file);
        return true;
    }
};
}
