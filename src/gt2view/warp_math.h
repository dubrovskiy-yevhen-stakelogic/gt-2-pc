#pragma once
// Camera-relative projection and pose math adapted from the RDR Quest runtime.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace gt2view::warp {
using M4=std::array<double,16>;
inline M4 identity() noexcept {M4 m{};m[0]=m[5]=m[10]=m[15]=1;return m;}
inline M4 mul(const M4& a,const M4& b) noexcept {
    M4 m{};
    for(int c=0;c<4;++c)for(int r=0;r<4;++r){double s=0;for(int k=0;k<4;++k)s+=a[k*4+r]*b[c*4+k];m[c*4+r]=s;}
    return m;
}
inline M4 fromFloat(const float* f) noexcept {M4 m{};for(int i=0;i<16;++i)m[i]=f[i];return m;}
inline bool invert(const M4& in,M4& out) noexcept {
    // Gauss-Jordan with partial pivoting on [A | I] (row-major scratch of the column-major input).
    double a[4][8]{};
    for(int r=0;r<4;++r){for(int c=0;c<4;++c)a[r][c]=in[c*4+r];a[r][4+r]=1;}
    for(int col=0;col<4;++col){
        int pivot=col;for(int r=col+1;r<4;++r)if(std::fabs(a[r][col])>std::fabs(a[pivot][col]))pivot=r;
        if(!(std::fabs(a[pivot][col])>1e-300))return false;
        if(pivot!=col)for(int k=0;k<8;++k)std::swap(a[pivot][k],a[col][k]);
        const double d=a[col][col];for(int k=0;k<8;++k)a[col][k]/=d;
        for(int r=0;r<4;++r)if(r!=col){const double f=a[r][col];if(f!=0)for(int k=0;k<8;++k)a[r][k]-=f*a[col][k];}
    }
    for(int r=0;r<4;++r)for(int c=0;c<4;++c)out[c*4+r]=a[r][4+c];
    for(double v:out)if(!std::isfinite(v))return false;
    return true;
}
inline M4 translation(double x,double y,double z) noexcept {M4 m=identity();m[12]=x;m[13]=y;m[14]=z;return m;}
// R = relPrev * T(posCur - posPrev) * inverse(relCur), single precision result.
inline bool reprojection(const float* relCur,const float* posCur,const float* relPrev,const float* posPrev,std::array<float,16>& out) noexcept {
    if(!relCur||!posCur||!relPrev||!posPrev)return false;
    for(int i=0;i<16;++i)if(!std::isfinite(relCur[i])||!std::isfinite(relPrev[i]))return false;
    for(int i=0;i<3;++i)if(!std::isfinite(posCur[i])||!std::isfinite(posPrev[i]))return false;
    M4 inv{};if(!invert(fromFloat(relCur),inv))return false;
    const M4 r=mul(mul(fromFloat(relPrev),translation(double(posCur[0])-posPrev[0],double(posCur[1])-posPrev[1],double(posCur[2])-posPrev[2])),inv);
    for(int i=0;i<16;++i){if(!std::isfinite(r[i])||std::fabs(r[i])>3e38)return false;out[i]=float(r[i]);}
    return true;
}
inline M4 rotation(const double q[4]) noexcept {
    const double x=q[0],y=q[1],z=q[2],w=q[3];
    M4 m=identity();
    m[0]=1-2*(y*y+z*z);m[1]=2*(x*y+z*w);m[2]=2*(x*z-y*w);
    m[4]=2*(x*y-z*w);m[5]=1-2*(x*x+z*z);m[6]=2*(y*z+x*w);
    m[8]=2*(x*z+y*w);m[9]=2*(y*z-x*w);m[10]=1-2*(x*x+y*y);
    return m;
}
inline M4 worldFromLocal(const float* eyeWorld,const float q[4],const float p[3],double unitsPerMetre) noexcept {
    double n=0;double qd[4];for(int i=0;i<4;++i){qd[i]=q[i];n+=qd[i]*qd[i];}
    n=std::sqrt(n);if(n>0)for(double& v:qd)v/=n;
    M4 e=rotation(qd);e[12]=p[0]*unitsPerMetre;e[13]=p[1]*unitsPerMetre;e[14]=p[2]*unitsPerMetre;
    // rigid inverse of e
    M4 inv=identity();
    for(int r=0;r<3;++r)for(int c=0;c<3;++c)inv[c*4+r]=e[r*4+c];
    for(int r=0;r<3;++r)inv[12+r]=-(inv[0*4+r]*e[12]+inv[1*4+r]*e[13]+inv[2*4+r]*e[14]);
    return mul(fromFloat(eyeWorld),inv);
}
struct PoseD {double q[4]{0,0,0,1};double p[3]{};};
inline void quaternionFrom(const M4& m,double q[4]) noexcept {
    // column-major rotation part; m[c*4+r]
    const double r00=m[0],r11=m[5],r22=m[10],r10=m[1],r01=m[4],r20=m[2],r02=m[8],r21=m[6],r12=m[9];
    const double t=r00+r11+r22;
    if(t>0){const double s=std::sqrt(t+1)*2;q[3]=0.25*s;q[0]=(r21-r12)/s;q[1]=(r02-r20)/s;q[2]=(r10-r01)/s;}
    else if(r00>r11&&r00>r22){const double s=std::sqrt(1+r00-r11-r22)*2;q[3]=(r21-r12)/s;q[0]=0.25*s;q[1]=(r01+r10)/s;q[2]=(r02+r20)/s;}
    else if(r11>r22){const double s=std::sqrt(1+r11-r00-r22)*2;q[3]=(r02-r20)/s;q[0]=(r01+r10)/s;q[1]=0.25*s;q[2]=(r12+r21)/s;}
    else{const double s=std::sqrt(1+r22-r00-r11)*2;q[3]=(r10-r01)/s;q[0]=(r02+r20)/s;q[1]=(r12+r21)/s;q[2]=0.25*s;}
    double n=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);if(n>0)for(int i=0;i<4;++i)q[i]/=n;
    if(q[3]<0)for(int i=0;i<4;++i)q[i]=-q[i];
}
// appSpaceDeltaPose = inverse(prev) * cur (pose of the current app space in the previous one),
// translation in metres. Rotation is orthonormalized (the stock camera is validated to 0.5 %).
inline bool deltaPose(const M4& prev,const M4& cur,double unitsPerMetre,PoseD& out) noexcept {
    if(!(unitsPerMetre>0))return false;
    M4 inv{};if(!invert(prev,inv))return false;
    const M4 d=mul(inv,cur);
    for(double v:d)if(!std::isfinite(v))return false;
    quaternionFrom(d,out.q);
    for(int i=0;i<3;++i)out.p[i]=d[12+i]/unitsPerMetre;
    return true;
}
inline double rotationDegrees(const PoseD& p) noexcept {
    const double w=std::fabs(p.q[3]);return w>=1?0:2*std::acos(w)*57.29577951308232;
}
inline double translationMetres(const PoseD& p) noexcept {return std::sqrt(p.p[0]*p.p[0]+p.p[1]*p.p[1]+p.p[2]*p.p[2]);}
}
