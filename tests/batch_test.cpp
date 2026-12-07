#include "../firmware/shared/BatchPlan.h"
#include <cassert>
using namespace wq;

static BatchPlan nh3AndNo2Reacting(){
    BatchPlan b;
    assert(b.start(7,true,0));
    assert(b.beginPrep(3,0));assert(b.endPrep(20000));
    assert(b.beginPrep(1,21000));assert(b.endPrep(41000));
    return b;
}

static void staleRouteCannotStartPrep(){
    BatchPlan b=nh3AndNo2Reacting();
    assert(b.canPrep(2,42000)); // A route prompt can be displayed now.
    // A 60 s wait after NO2 starts would previously admit a 60 s NO3 prep,
    // then reject it after reagents were added (image deadlines only 60 s apart).
    assert(!b.canPrep(2,101000));
    assert(!b.beginPrep(2,101000)); // Recheck even if the old prompt was confirmed.
    assert(b.running()&&b.work==BatchWork::None&&b.owner==0&&b.workAt==0);
    assert(b.started==5&&b.reacting==5&&b.imaged==0&&b.drained==0);
    assert(b.reactionAt[0]==41000&&b.reactionAt[1]==0&&b.reactionAt[2]==20000);
    assert(b.nextPrep()==2);
}

static void admissionBoundaries(uint32_t at){
    BatchPlan b;
    assert(b.start(3,false,at));assert(b.beginPrep(1,at));assert(b.endPrep(at));
    // NO3's latest possible deadline is 120+90 s away. Reserve another 70 s
    // before NO2's deadline: exact separation is allowed; one ms less is not.
    assert(b.canPrep(2,at+20000u));assert(!b.canPrep(2,at+20001u));
    BatchPlan late=b;
    assert(b.beginPrep(2,at+20000u));assert(b.endPrep(at+109999u));
    assert(late.beginPrep(2,at+20000u));assert(!late.endPrep(at+110000u));

    BatchPlan c;
    assert(c.start(5,false,at));assert(c.beginPrep(3,at));assert(c.endPrep(at));
    // NO2 can finish before NH3's reserved window, or start its reaction
    // late enough to put its image after that window, but never inside it.
    assert(c.canPrep(1,at+140000u));assert(!c.canPrep(1,at+140001u));
    assert(!c.canPrep(1,at+369999u));assert(c.canPrep(1,at+370000u));
    assert(c.canPrep(1,at+499999u));assert(!c.canPrep(1,at+500000u));
    assert(!c.canPrep(1,at+600000u));
    assert(c.beginPrep(1,at+370000u));assert(c.endPrep(at+459999u));
}

static void fullBatchCompletesAfterDeferredPrep(){
    BatchPlan b=nh3AndNo2Reacting();
    assert(!b.beginPrep(2,101000));
    assert(b.due(340999)==0);assert(b.beginImage(1,341000));
    assert(b.endImage(400999)); // Use almost all of the image budget.
    assert(!b.beginPrep(2,401000)); // NH3 still has a conflicting deadline.
    assert(b.beginImage(3,620000));assert(b.endImage(679999));
    assert(b.beginPrep(2,680000));assert(b.endPrep(740000));
    assert(b.due(859999)==0);assert(b.beginImage(2,860000));
    assert(b.endImage(919999));assert(b.imaged==7);
    for(uint8_t id=1;id<=3;++id){assert(b.beginDrain(id,920000));assert(b.endDrain());}
    assert(b.beginTotal(921000));assert(b.finish());assert(b.state==BatchState::Complete);
}

int main(){
    staleRouteCannotStartPrep();
    admissionBoundaries(0);
    admissionBoundaries(UINT32_MAX-10000u); // Admission and prep across millis() rollover.
    fullBatchCompletesAfterDeferredPrep();
    BatchPlan b;
    assert(!b.start(0,false,0));assert(!b.start(8,false,0));assert(!b.start(3,true,0));
    assert(b.start(7,true,0));assert(!b.start(7,true,0));assert(batchRequiredCal(7)==0x7f);
    assert(batchRequiredCal(1)==3&&batchRequiredCal(2)==0x1c&&batchRequiredCal(4)==0x60);
    assert(b.nextPrep()==3);assert(!b.beginPrep(1,0));assert(b.beginPrep(3,0));
    assert(!b.beginPrep(1,1));assert(b.endPrep(20000));assert(b.reacting==4);
    assert(b.beginPrep(1,21000));assert(b.endPrep(41000));assert(b.reacting==5);
    assert(b.beginPrep(2,42000));assert(b.endPrep(62000));assert(b.reacting==7);
    assert(!b.beginDrain(1,62000));assert(!b.beginTotal(62000));
    assert(b.due(181999)==0);assert(b.due(182000)==2);assert(b.beginImage(2,182000));
    assert(b.dispatchAllowed(191999));assert(!b.dispatchAllowed(192000));
    assert(!b.beginImage(1,182001));assert(!b.canEndImage(242000));assert(!b.endImage(242000));assert(b.endImage(182001));assert(b.imaged==2);assert(!b.nextDrain());
    assert(b.beginImage(1,341000));assert(b.endImage(341001));
    assert(b.beginImage(3,620000));assert(b.endImage(620001));assert(b.imaged==7);
    for(uint8_t id=1;id<=3;++id){assert(b.nextDrain()==id);assert(b.beginDrain(id,621000));assert(b.endDrain());}
    assert(b.beginTotal(622000));assert(b.finish());assert(b.held()&&!b.running());assert(!b.start(1,false,0));assert(b.reset());
    assert(b.start(2,false,0));assert(b.nextPrep()==2);assert(b.beginPrep(2,0));assert(!b.endPrep(BATCH_PREP_MS));b.fault();assert(b.reset());
    assert(b.start(3,false,0));assert(b.beginPrep(1,0));assert(b.endPrep(1000));
    assert(b.canPrep(2,1001));assert(!b.canPrep(2,201000));
    assert(b.beginPrep(2,1001));assert(b.endPrep(2000));b.fault();assert(b.reset());
    assert(b.start(3,false,0));assert(b.beginPrep(1,0));assert(b.endPrep(0));
    assert(b.beginPrep(2,0));
    // Retain the final guard against an already in-flight conflicting state.
    b.reactionAt[0]=uint32_t(0)-180000u;
    assert(!b.endPrep(0));b.fault();assert(b.reset());
    assert(b.start(1,false,UINT32_MAX-100));assert(b.beginPrep(1,UINT32_MAX-100));assert(b.endPrep(UINT32_MAX-100));
    assert(!b.due(299898));assert(b.due(299899)==1);assert(!b.beginImage(1,309899));assert(b.beginImage(1,299899));assert(b.endImage(299900));
    assert(!b.beginTotal(300000));assert(b.beginDrain(1,300000));assert(b.endDrain());assert(b.beginTotal(300001));assert(b.finish());
}
