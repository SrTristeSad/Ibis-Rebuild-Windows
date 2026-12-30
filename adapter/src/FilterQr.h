// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>

namespace rebuild::effects {
// Byte mode, UTF-8 ECI when needed. Versions 1-5, correction L/M/H.
// Version 5-H has two shorter blocks before the two longer ones.
struct Qr {
    using Bytes=std::vector<unsigned char>;
    int size=0;
    Bytes cells;
    static unsigned char multiply(int a,int b){
        int r=0;
        for(;b;b>>=1){
            if(b&1)r^=a;
            a=(a<<1)^((a&128)?0x11d:0);
        }
        return static_cast<unsigned char>(r);
    }
    static Bytes parity(const Bytes &data,int degree){
        Bytes divisor(degree),rem(degree);
        divisor.back()=1;
        int root=1;
        for(int i=0;i<degree;i++){
            for(int j=0;j<degree;j++){
                divisor[j]=multiply(divisor[j],root);
                if(j+1<degree)divisor[j]^=divisor[j+1];
            }
            root=multiply(root,2);
        }
        for(auto b:data){
            int lead=b^rem[0];
            for(int j=0;j<degree;j++)rem[j]=(j+1<degree?rem[j+1]:0)^multiply(divisor[j],lead);
        }
        return rem;
    }
    bool encode(const std::string &text,int level){
        constexpr int totals[]={26,44,70,100,134};
        constexpr int ecc[][5]={{7,10,15,20,26},{10,16,26,18,24},{17,28,22,16,22}};
        constexpr int blocks[][5]={{1,1,1,1,1},{1,1,1,2,2},{1,1,2,4,4}};
        if(text.empty()||text.size()>106||level<0||level>2)return false;
        bool utf=std::any_of(text.begin(),text.end(),[](unsigned char c){return c>=128;});
        int v=0,count=0,n=0,degree=0;
        for(;v<5;v++){
            n=blocks[level][v];degree=ecc[level][v];count=totals[v]-n*degree;
            if(12+(utf?12:0)+int(text.size())*8<=count*8)break;
        }
        if(v==5)return false;
        Bytes data(count);
        int bit=0;
        auto put=[&](int value,int length){
            for(int i=length-1;i>=0;--i,++bit)data[bit/8]|=((value>>i)&1)<<(7-bit%8);
        };
        if(utf){put(7,4);put(26,8);}
        put(4,4);put(int(text.size()),8);
        for(unsigned char b:text)put(b,8);
        int start=(std::min(count*8,bit+4)+7)/8;
        for(int i=start;i<count;i++)data[i]=(i-start)%2?0x11:0xec;
        std::vector<Bytes> parts,checks;
        for(int i=0,k=0;i<n;i++){
            int len=count/n+(i>=n-count%n);
            parts.emplace_back(data.begin()+k,data.begin()+k+len);
            checks.push_back(parity(parts.back(),degree));k+=len;
        }
        Bytes stream;
        for(const auto *series:{&parts,&checks})
            for(int i=0;i<int(series->back().size());i++)
                for(const auto &part:*series)if(i<int(part.size()))stream.push_back(part[i]);
        size=21+4*v;
        cells.assign(size*size,2);
        auto set=[&](int x,int y,int value){
            if(x>=0&&x<size&&y>=0&&y<size)cells[y*size+x]=value;
        };
        for(int i=0;i<size;i++){set(i,6,1-i%2);set(6,i,1-i%2);}
        for(int i=0;i<3;i++)for(int y=-4;y<=4;y++)for(int x=-4;x<=4;x++){
            int d=std::max(std::abs(x),std::abs(y));
            set((i==1?size-4:3)+x,(i==2?size-4:3)+y,d!=2&&d!=4);
        }
        if(v)for(int y=-2;y<=2;y++)for(int x=-2;x<=2;x++)
            set(size-7+x,size-7+y,std::max(std::abs(x),std::abs(y))!=1);
        // Mask pattern zero, with the matching two protected format copies.
        int fmt=(level==0?1:level==1?0:2)<<3,r=fmt;
        for(int i=0;i<10;i++)r=(r<<1)^((r>>9)*0x537);
        fmt=((fmt<<10)|r)^0x5412;
        for(int i=0;i<15;i++){
            int b=(fmt>>i)&1;
            if(i<8)set(8,i<6?i:i+1,b);else set(i==8?7:14-i,8,b);
            if(i<8)set(size-1-i,8,b);else set(8,size-15+i,b);
        }
        set(8,size-8,1);bit=0;
        bool up=true;
        for(int right=size-1;right>0;right-=2,up=!up){
            if(right==6)--right;
            for(int i=0;i<size;i++)for(int x=right;x>=right-1;x--){
                int y=up?size-1-i:i;
                if(cells[y*size+x]!=2)continue;
                int b=bit<int(stream.size())*8?(stream[bit/8]>>(7-bit%8))&1:0;
                set(x,y,b^((x+y)%2==0));++bit;
            }
        }
        return bit>=int(stream.size())*8&&bit<int(stream.size())*8+8;
    }
};
}
