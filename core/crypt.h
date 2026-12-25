// Copied verbatim from Hex Appeal (runtime/src/game_archive.cpp: rot, word, fileSeed, decrypt), TASx69's own code
// under the Zero-Clause BSD licence (the same as F.A.P.S's own, LICENSE). Hex Appeal's notices say CrimsonForge (MIT) was used
// to verify this decoder; no CrimsonForge code is here. Only the namespace and this header comment are new.
#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace hexcrypt {
using std::string_view;
inline uint32_t rot(uint32_t value,unsigned bits){return value<<bits|value>>(32-bits);}
inline uint32_t word(string_view value){
    uint32_t result=0;
    std::memcpy(&result,value.data(),value.size());
    return result;
}
inline uint32_t fileSeed(string_view name){
    uint32_t a=0xdeadbeef+0xc5ede+static_cast<uint32_t>(name.size()),b=a,c=a;
    while(name.size()>12){
        a+=word(name.substr(0,4));b+=word(name.substr(4,4));c+=word(name.substr(8,4));
        a=(a-c)^rot(c,4);c+=b;b=(b-a)^rot(a,6);a+=c;c=(c-b)^rot(b,8);b+=a;
        a=(a-c)^rot(c,16);c+=b;b=(b-a)^rot(a,19);a+=c;c=(c-b)^rot(b,4);b+=a;
        name.remove_prefix(12);
    }
    if(name.empty())return c;
    a+=word(name.substr(0,4));
    if(name.size()>4)b+=word(name.substr(4,4));
    if(name.size()>8)c+=word(name.substr(8,4));
    c=(c^b)-rot(b,14);a=(a^c)-rot(c,11);b=(b^a)-rot(a,25);c=(c^b)-rot(b,16);
    a=(a^c)-rot(c,4);b=(b^a)-rot(a,14);return (c^b)-rot(b,24);
}
inline void decrypt(std::string& data,string_view name){
    const auto seed=fileSeed(name);
    const auto k=seed^0x60616263;
    std::array<uint32_t,16> state{{0x61707865,0x3320646e,0x79622d32,0x6b206574,
        k,k^0xa0a0a0a,k^0xc0c0c0c,k^0x6060606,k^0xe0e0e0e,k^0xa0a0a0a,k^0x6060606,k^0x2020202,
        seed,seed,seed,seed}};
    for(size_t offset=0;offset<data.size();offset+=64){
        auto block=state;
        const auto quarter=[&](int a,int b,int c,int d){
            block[a]+=block[b];block[d]=rot(block[d]^block[a],16);
            block[c]+=block[d];block[b]=rot(block[b]^block[c],12);
            block[a]+=block[b];block[d]=rot(block[d]^block[a],8);
            block[c]+=block[d];block[b]=rot(block[b]^block[c],7);
        };
        for(int i=0;i<10;++i){
            quarter(0,4,8,12);quarter(1,5,9,13);quarter(2,6,10,14);quarter(3,7,11,15);
            quarter(0,5,10,15);quarter(1,6,11,12);quarter(2,7,8,13);quarter(3,4,9,14);
        }
        for(size_t i=0;i<block.size();++i)block[i]+=state[i];
        const auto* key=reinterpret_cast<const unsigned char*>(block.data());
        for(size_t i=0;i<std::min<size_t>(64,data.size()-offset);++i)data[offset+i]^=key[i];
        if(!++state[12])++state[13];
    }
}
}  // namespace hexcrypt
