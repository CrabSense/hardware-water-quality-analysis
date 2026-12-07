#include "../firmware/shared/PumpEstimates.h"
#include <cassert>
#include <initializer_list>
#include <limits>
using namespace wq;

static bool near(double value,double expected){return std::fabs(value-expected)<0.000001;}

int main(){
    PumpEstimate result;
    assert(estimateDose(50,50,5,result)&&result.volumeUl==250&&result.milliseconds==300);
    assert(!result.belowCalibrationMin()&&!result.abovePulseMax()&&!result.abovePrimeMax());
    assert(estimateDose(50,50,7,result)&&result.volumeUl==350&&result.milliseconds==420);
    assert(estimateDose(50,40,5,result)&&result.volumeUl==200&&result.milliseconds==240);
    assert(result.belowCalibrationMin()); // Never clamp this estimate to 250 ms.
    assert(estimateVolumeTime(5000,1500,result)&&result.milliseconds==200);
    assert(estimateVolumeTime(5000,2000,result)&&result.milliseconds==150);

    // Geometry uses inner diameter and retains unrounded uL until the final ms.
    // Rounding 245.4369 uL to 245 first would incorrectly produce 294 ms.
    assert(estimatePrime(2500,50,result)&&near(result.volumeUl,245.4369260617026)&&result.milliseconds==295);
    assert(estimatePrime(2500,500,result)&&near(result.volumeUl,2454.369260617026)&&result.milliseconds==2945);
    assert(estimatePrime(3000,1000,result)&&near(result.volumeUl,7068.583470577035)&&result.milliseconds==8482);
    assert(estimatePrime(3000,10000,result)&&near(result.volumeUl,70685.83470577035)&&result.milliseconds==84823);
    assert(result.abovePulseMax()&&result.abovePrimeMax()); // No clamp or automatic split.
    assert(estimatePrime(10000,100000,result)&&result.milliseconds==9424778);

    // Positive nearest rounding, including the half-ms boundary and tiny inputs.
    assert(estimateVolumeTime(1.49,60,result)&&result.milliseconds==1);
    assert(estimateVolumeTime(1.5,60,result)&&result.milliseconds==2);
    assert(estimateDose(10000,1,1,result)&&result.milliseconds==0&&result.belowCalibrationMin());
    assert(estimatePrime(1,1,result)&&result.milliseconds==0&&result.belowCalibrationMin());
    assert(estimateVolumeTime(249,60,result)&&result.belowCalibrationMin());
    assert(estimateVolumeTime(250,60,result)&&!result.belowCalibrationMin());
    assert(estimateVolumeTime(10000,60,result)&&!result.abovePulseMax());
    assert(estimateVolumeTime(10001,60,result)&&result.abovePulseMax());
    assert(estimateVolumeTime(60000,60,result)&&!result.abovePrimeMax());
    assert(estimateVolumeTime(60001,60,result)&&result.abovePrimeMax());

    // Reject invalid or oversized inputs before converting to integer duration.
    for(double value:{0.0,-1.0,std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::max(),ESTIMATE_MAX_VOLUME_UL+1.0}){
        result={123,456};assert(!estimateVolumeTime(value,50,result));
        assert(result.volumeUl==0&&result.milliseconds==0);
    }
    assert(!estimateVolumeTime(250,0,result));
    assert(!estimateVolumeTime(250,ESTIMATE_MAX_FLOW_ML_MIN+1,result));
    assert(!estimateVolumeTime(250,UINT32_MAX,result));
    assert(estimateVolumeTime(ESTIMATE_MAX_VOLUME_UL,1,result)&&result.milliseconds==600000000);
    assert(!estimateDose(50,0,5,result));assert(!estimateDose(50,50,0,result));
    assert(!estimateDose(50,ESTIMATE_MAX_DROP_UL+1,5,result));
    assert(!estimateDose(50,50,ESTIMATE_MAX_DROPS+1,result));
    assert(!estimateDose(50,UINT32_MAX,UINT32_MAX,result));
    assert(estimateDose(1,ESTIMATE_MAX_DROP_UL,ESTIMATE_MAX_DROPS,result)&&result.milliseconds==60000000);
    assert(!estimatePrime(0,500,result));assert(!estimatePrime(2500,0,result));
    assert(!estimatePrime(ESTIMATE_MAX_INNER_DIAMETER_UM+1,500,result));
    assert(!estimatePrime(2500,ESTIMATE_MAX_LENGTH_MM+1,result));
    assert(!estimatePrime(UINT32_MAX,UINT32_MAX,result));
    assert(result.volumeUl==0&&result.milliseconds==0);
}
