#include "../game-adapters/liberty-pro-max/llmp_trainer_policy.h"
#include <cassert>
using namespace llmp_native;
int main(){
 TrainerDirtTarget t{1,2,3,1};TrainerPaintColours v{133,0};int reads=0,writes=0,ids=0;bool stick=true,drift=false;
 auto identify=[&]{++ids;return t;};
 auto read=[&](uint32_t car){assert(car==2);++reads;return v;};
 auto write=[&](uint32_t car,TrainerPaintColours value){assert(car==2);++writes;if(stick)v=value;if(drift)t.model=4;};
 auto act=[&](TrainerPaint a){return trainer_paint_action(a,identify,read,write);};
 assert(act(TrainerPaint::PrimaryNext)==TrainerPaintResult::Applied&&(v==TrainerPaintColours{0,0}));
 assert(act(TrainerPaint::PrimaryPrevious)==TrainerPaintResult::Applied&&(v==TrainerPaintColours{133,0}));
 assert(act(TrainerPaint::SecondaryPrevious)==TrainerPaintResult::Applied&&(v==TrainerPaintColours{133,133}));
 assert(act(TrainerPaint::SecondaryNext)==TrainerPaintResult::Applied&&(v==TrainerPaintColours{133,0}));
 assert(writes==4);
 assert(act(TrainerPaint(99))==TrainerPaintResult::Unavailable&&writes==4);
 t.driver=7;int old=reads;assert(act(TrainerPaint::PrimaryNext)==TrainerPaintResult::Unavailable&&reads==old&&writes==4);t.driver=1;
 v={-1,0};assert(act(TrainerPaint::PrimaryNext)==TrainerPaintResult::Unavailable&&writes==4);
 v={0,134};assert(act(TrainerPaint::PrimaryNext)==TrainerPaintResult::Unavailable&&writes==4);
 v={8,9};stick=false;assert(act(TrainerPaint::PrimaryNext)==TrainerPaintResult::Unconfirmed&&writes==5);
 v={8,9};stick=true;drift=true;old=reads;assert(act(TrainerPaint::PrimaryNext)==TrainerPaintResult::Unconfirmed&&writes==6&&reads==old+1);
 t={1,2,3,1};v={8,9};ids=0;drift=false;old=reads;auto changed=[&]{if(++ids==2)t.car=9;return t;};
 assert(trainer_paint_action(TrainerPaint::SecondaryNext,changed,read,write)==TrainerPaintResult::Unavailable&&writes==6&&reads==old+1);
 // If the native modifies the unselected slot, the action is not confirmed.
 t={1,2,3,1};v={8,9};auto wrong=[&](uint32_t,TrainerPaintColours x){v={x.primary,x.secondary+1};};
 assert(trainer_paint_action(TrainerPaint::PrimaryNext,identify,read,wrong)==TrainerPaintResult::Unconfirmed);
}
