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
    std::vector<uint8_t> image_,stack_;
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
        // Validate and count the original imports. Do NOT bind all unknown
        // ordinals as functions: data imports require separate kernel data.
        bool end=false;
        for(uint32_t i=0;i<400;++i){
            auto* p=table_.span(img.kernel_thunk+i*4,4);
            if(!p)break;
            uint32_t v=0;std::memcpy(&v,p,4);
            if(!v){end=true;break;}
            if(!(v&0x80000000u)||(v&0x7fffffffu)>=400){error="invalid kernel ordinal";return false;}
            ++import_count;
        }
        if(!end){error="unterminated kernel imports";return false;}
        title=img.title_id;entry=img.entry;stack_top=stack_va+stack_bytes;
        return true;
    }
};
}
