#pragma once
#include <stdint.h>

// The independent kick voice retains the 0.2.0 sample arithmetic.
struct Hits {
    int kickFlash=0, kickAge=0;
    double kickLast=0, kickCarry=0;
    double kickPhase=0, kickHz=0, kickBend=0, kickSnap=0, kickAmp=0;
    double kickBendMul=0, kickSnapMul=0, kickAmpMul=0, kickSeed=1;
};

inline void clearHits(Hits& h) {
    h.kickAge=0;
    h.kickFlash=0;
    h.kickLast=0;
}

inline void fireHit(Hits& h, int rate, double variation) {
    h.kickAge=1;
    h.kickFlash=uint16_t(0.120*rate+0.5);
    h.kickCarry=h.kickLast;
    h.kickSeed=1597.0+18749.0*uint16_t(variation*65535.0);
    h.kickPhase=0;
    h.kickHz=46.5+3*variation;
    h.kickBend=66+6*variation;
    h.kickSnap=188-40*variation;
    h.kickAmp=2.67+0.23*variation;
    h.kickBendMul=1-1/(rate*0.018);
    h.kickSnapMul=1-1/(rate*0.0032);
    h.kickAmpMul=1-1/(rate*(0.092+0.012*variation));
}

// Park-Miller with a 16-bit quotient and an exactly representable product.
inline double hitNoiseStep(double seed) {
    double x=48271.0*seed;
    return x-2147483647.0*uint16_t(x/2147483647.0);
}
inline double hitSaturate(double x) {
    double z=x>3 ? 3 : (x< -3 ? -3 : x);
    return z*(27+z*z)/(27+9*z*z);
}
inline double hitRise(double seconds) {
    return seconds<=0 ? 0 : (seconds>=0.00055 ? 1 : seconds/0.00055);
}
inline double hitSample(Hits& h, int rate) {
    if (h.kickFlash>0) h.kickFlash--;
    if (h.kickAge>0) {
        double t=h.kickAge*1.0/rate;
        // Fast beater transient, then a slower drop to the resonant body.
        h.kickPhase+=2*(h.kickHz+h.kickBend+h.kickSnap)/rate;
        if (h.kickPhase>=1) h.kickPhase-=2;
        double p=h.kickPhase;
        double q=4*p*(1-(p<0 ? -p : p));
        double sine=q*(0.775+0.225*(q<0 ? -q : q));
        h.kickSeed=hitNoiseStep(h.kickSeed);
        double tick=(h.kickSeed/1073741824.0-1)*h.kickSnap*0.0035;
        double body=286*hitSaturate(sine*h.kickAmp+tick);
        h.kickBend*=h.kickBendMul;
        h.kickSnap*=h.kickSnapMul;
        h.kickAmp*=h.kickAmpMul;
        double fade=t<=0.335 ? 1 : (0.465-t)/0.130;
        h.kickLast=h.kickCarry+hitRise(t)*(body*fade-h.kickCarry);
        if (++h.kickAge>=rate*0.465) {
            h.kickLast=0;
            h.kickAge=0;
        }
    }
    return h.kickLast;
}
