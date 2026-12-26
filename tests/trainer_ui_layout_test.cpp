// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_trainer_ui.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
using namespace llmp_native;
static std::pair<float,float> center(TrainerUiBox r){return {r.x+r.w/2,r.y+r.h/2};}
static std::string escape(std::string_view s){std::string v;for(char c:s)switch(c){case '&':v+="&amp;";break;case '<':v+="&lt;";break;case '>':v+="&gt;";break;default:v+=c;}return v;}
int main(int argc,char** argv){
    auto base=TrainerUiLayout::make(24,0,0,1.f);
    assert(base.shown()==7&&base.first==0);
    assert(TrainerUiLayout::make(24,5,0,1).first==0);
    assert(TrainerUiLayout::make(24,7,0,1).first==1);
    assert(TrainerUiLayout::make(24,6,1,1).first==1);
    assert(TrainerUiLayout::make(24,0,17,1).first==0);
    assert(TrainerUiLayout::make(24,999,999,1).first==17);
    assert(TrainerUiLayout::make(0,0,0,1).shown()==0);
    auto [x,y]=center(base.row(2));auto [u,v]=center(base.row(4));
    assert(base.hit(x,y)==(TrainerHit{TrainerHitKind::Row,2}));
    assert(base.hit(.1f,.1f).kind==TrainerHitKind::None);
    assert(base.hit(std::numeric_limits<float>::quiet_NaN(),y).kind==TrainerHitKind::None);
    assert(TrainerUiLayout::make(24,0,0,.4f).hit(x,y).kind==TrainerHitKind::None);
    auto [bx,by]=center(base.back());auto [cx,cy]=center(base.close());
    auto [dx,dy]=center(base.down());auto [ux,uy]=center(base.up());
    assert(base.hit(bx,by).kind==TrainerHitKind::Back&&base.hit(cx,cy).kind==TrainerHitKind::Close);
    assert(base.hit(dx,dy).kind==TrainerHitKind::Down&&base.hit(ux,uy).kind==TrainerHitKind::None);
    TrainerMouse mouse;
    auto hit=[&](bool enabled,bool down,float xx,float yy,uint64_t token=1){return mouse.update(enabled,down,xx,yy,base,token);};
    // Held input across open/focus never creates an action.
    assert(hit(true,true,x,y).kind==TrainerHitKind::None);
    assert(hit(true,false,x,y).kind==TrainerHitKind::None);
    assert(hit(true,true,x,y).kind==TrainerHitKind::None);
    assert(hit(true,true,x,y).kind==TrainerHitKind::None);
    assert(hit(true,false,x,y)==(TrainerHit{TrainerHitKind::Row,2}));
    assert(hit(true,false,x,y).kind==TrainerHitKind::None);
    hit(true,true,x,y);assert(hit(true,false,u,v).kind==TrainerHitKind::None);
    hit(true,true,x,y);assert(hit(true,false,x,y,2).kind==TrainerHitKind::None);
    hit(true,true,x,y,2);hit(false,true,x,y,2);assert(hit(true,false,x,y,2).kind==TrainerHitKind::None);
    hit(true,true,cx,cy,2);assert(hit(true,false,cx,cy,2).kind==TrainerHitKind::Close);
    hit(true,true,bx,by,2);assert(hit(true,false,bx,by,2).kind==TrainerHitKind::Back);
    hit(true,true,dx,dy,2);assert(hit(true,false,dx,dy,2).kind==TrainerHitKind::Down);
    hit(true,true,x,y,2);assert(hit(false,false,x,y,2).kind==TrainerHitKind::None);
    mouse.reset();assert(hit(true,true,x,y).kind==TrainerHitKind::None);
    const std::vector<TrainerUiRow> rows={{"Player","Health, armour and character options",false},{"Avatar","Appearance for other players",false},{"Wanted level","Police attention and stars",true},{"Spawn vehicle","Cars, bikes, emergency and aircraft",true},{"My vehicle","Repair, boost and protection",true},{"Weapons","Equip weapons",true},{"World","Time, weather and effects",true},{"Chaos","Offline only",true}};
    auto layout=TrainerUiLayout::make(rows.size(),2,0,1.f);
    std::ostringstream svg;svg<<"<svg xmlns='http://www.w3.org/2000/svg' width='1280' height='720' viewBox='0 0 1280 720'><rect width='1280' height='720' fill='#141b20'/><text x='32' y='34' font-family='sans-serif' font-size='15' fill='#ffca66'>ACTUAL TRAINER DRAW-COMMAND PREVIEW · NO GAME</text>";
    size_t textCount=0;std::vector<std::string> labels;
    TrainerUi::draw([&](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
        assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1.001f&&y+h<=1.001f);svg<<"<rect x='"<<x*1280<<"' y='"<<y*720<<"' width='"<<w*1280<<"' height='"<<h*720<<"' fill='rgb("<<r<<","<<g<<","<<b<<")' opacity='"<<a/255.f<<"'/>";
    },[&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){
        assert(x>=0&&y>=0&&y<1&&x+F10Layout::estimate(value,scale)<=.965f&&value.size()<=128);
        ++textCount;labels.push_back(value);svg<<"<text x='"<<x*1280<<"' y='"<<(y+scale*.046f)*720<<"' font-family='sans-serif' font-size='"<<scale*52<<"' fill='rgb("<<r<<","<<g<<","<<b<<")'>"<<escape(value)<<"</text>";
    },layout,czech_ui()?"TRAINER":"TRAINER",czech_ui()?"TRAINER POZASTAVEN":"TRAINER PAUSED",czech_ui()?"Prava jsou pozastavena behem mise.":"Trainer actions are suspended during the mission.",rows,2,true);
    assert(textCount<=TrainerUiLayout::text_budget);
    auto has=[&](std::string_view needle){return std::any_of(labels.begin(),labels.end(),[&](auto& label){return label.find(needle)!=std::string::npos;});};
    assert(has(czech_ui()?"ZAMCENO":"LOCKED")&&has(czech_ui()?"KLAVESNICE":"KEYBOARD"));
    svg<<"</svg>";if(argc==2){std::ofstream o(argv[1]);o<<svg.str();assert(o.good());}
    std::cout<<"Shared F4 presentation, viewport and fail-closed mouse hit/press/release passed; actual game mouse ownership not verified\n";
}
