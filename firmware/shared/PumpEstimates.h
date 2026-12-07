#pragma once
#include "DosingCalibration.h"
#include <cmath>

namespace wq {
// Planning calculations only: nominal flow and an assumed drop size are not
// measured calibration, endpoint detection, or permission to run an output.
constexpr uint32_t ESTIMATE_DOSING_FLOW_ML_MIN=50;
constexpr uint32_t ESTIMATE_ASSUMED_DROP_UL=50;
constexpr uint32_t ESTIMATE_SAMPLE_VOLUME_UL=5000;
constexpr uint32_t ESTIMATE_SAMPLE_MIN_FLOW_ML_MIN=1500;
constexpr uint32_t ESTIMATE_SAMPLE_MAX_FLOW_ML_MIN=2000;
constexpr uint32_t ESTIMATE_MAX_FLOW_ML_MIN=10000;
constexpr uint32_t ESTIMATE_MAX_DROP_UL=1000;
constexpr uint32_t ESTIMATE_MAX_DROPS=1000;
constexpr uint32_t ESTIMATE_MAX_INNER_DIAMETER_UM=10000;
constexpr uint32_t ESTIMATE_MAX_LENGTH_MM=100000;
constexpr double ESTIMATE_MAX_VOLUME_UL=10000000.0;

struct PumpEstimate {
    double volumeUl=0;
    uint32_t milliseconds=0;
    bool belowCalibrationMin()const{return milliseconds<CAL_MIN_MS;}
    bool abovePulseMax()const{return milliseconds>MAX_PULSE_MS;}
    bool abovePrimeMax()const{return milliseconds>MAX_PRIME_MS;}
};

inline bool estimateVolumeTime(double volumeUl,uint32_t flowMlMin,PumpEstimate& out){
    out={};
    if(!std::isfinite(volumeUl)||volumeUl<=0||volumeUl>ESTIMATE_MAX_VOLUME_UL
        ||!flowMlMin||flowMlMin>ESTIMATE_MAX_FLOW_ML_MIN)return false;
    // 1 mL = 1000 uL; 1 minute = 60000 ms. Round only the final duration.
    const double rawMs=volumeUl*60.0/double(flowMlMin);
    const double roundedMs=std::floor(rawMs+0.5);
    if(!std::isfinite(rawMs)||!std::isfinite(roundedMs)||roundedMs<0
        ||roundedMs>double(UINT32_MAX))return false;
    out.volumeUl=volumeUl;out.milliseconds=uint32_t(roundedMs);
    // A small positive estimate may round to zero. Report it as below the
    // calibration minimum; never increase it to a runnable pulse or dose.
    return true;
}

inline bool estimateDose(uint32_t flowMlMin,uint32_t dropUl,uint32_t drops,PumpEstimate& out){
    out={};
    if(!dropUl||dropUl>ESTIMATE_MAX_DROP_UL||!drops||drops>ESTIMATE_MAX_DROPS)return false;
    const uint64_t volumeUl=uint64_t(dropUl)*drops;
    return estimateVolumeTime(double(volumeUl),flowMlMin,out);
}

inline bool estimatePrime(uint32_t innerDiameterUm,uint32_t lengthMm,PumpEstimate& out){
    out={};
    if(!innerDiameterUm||innerDiameterUm>ESTIMATE_MAX_INNER_DIAMETER_UM
        ||!lengthMm||lengthMm>ESTIMATE_MAX_LENGTH_MM)return false;
    // Inner diameter is required. mm^3 = uL. This is the geometric volume of
    // the tube only, at the nominal DOSING flow, not a measured prime endpoint.
    constexpr double pi=3.14159265358979323846;
    const double diameterMm=double(innerDiameterUm)/1000.0;
    const double volumeUl=pi*diameterMm*diameterMm*double(lengthMm)/4.0;
    return estimateVolumeTime(volumeUl,ESTIMATE_DOSING_FLOW_ML_MIN,out);
}
}
