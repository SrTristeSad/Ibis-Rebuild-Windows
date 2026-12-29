// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>

namespace rebuild {
// All factors are normalized. The user-selected layer/brush opacity is
// applied separately when the gesture's coverage is committed.
struct StrokeProfile {
    enum class Blend { Maximum, Over, Add };
    Blend blend=Blend::Maximum;
    double startSize=1,endSize=1,startOpacity=1,endOpacity=1;
    bool decrease=false,constant=false;

    bool needsLength()const{
        return startSize!=1||endSize!=1||startOpacity!=1||endOpacity!=1||decrease;
    }
    // Smoothly join the end settings to the full-strength middle half.
    static double envelope(double t,double start,double end){
        const double x=std::clamp(4*std::min(t,1-t),0.,1.);
        const double edge=t<.5?start:end;
        return edge+(1-edge)*x*x*(3-2*x);
    }
    struct Factors {double width,opacity;};
    Factors at(double distance,double length)const{
        if(length<=0)return {1,1};
        const double t=std::clamp(distance/length,0.,1.);
        return {envelope(t,startSize,endSize),
                envelope(t,startOpacity,endOpacity)*(decrease?1-t:1.)};
    }
    unsigned char combine(int previous,int value)const{
        if(blend==Blend::Add)return std::min(255,previous+value);
        if(blend==Blend::Over)return previous+((255-previous)*value+127)/255;
        return std::max(previous,value);
    }
};
}
