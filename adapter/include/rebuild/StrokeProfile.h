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

    // Softness is the fraction of the radius occupied by a smooth edge.
    // Keep the global amount as a floor. Each point can soften it further.
    struct SoftEdge {
        double base=0,begin=0,middle=0,end=0,jitter=0;
        bool active()const{return base||begin||middle||end||jitter;}
        bool needsLength()const{return begin!=middle||end!=middle;}
        static double smooth(double t){return t*t*(3-2*t);}
        double amount(double distance,double length,double noise)const{
            const double t=length>0?std::clamp(distance/length,0.,1.):.5;
            const double extra=t<.5?begin+(middle-begin)*smooth(2*t):
                                      middle+(end-middle)*smooth(2*t-1);
            return std::clamp(base+(1-base)*extra+jitter*(2*noise-1),0.,1.);
        }
        static double falloff(double radial,double softness){
            if(softness<=0)return 1.;
            return smooth(std::clamp((1-radial)/softness,0.,1.));
        }
    } edge;

    bool needsLength()const{
        return edge.needsLength()||startSize!=1||endSize!=1||startOpacity!=1||endOpacity!=1||decrease;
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
