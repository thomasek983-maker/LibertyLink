// SPDX-License-Identifier: GPL-3.0-only
// Shared F4 presentation and pointer geometry only. This module has no game
// native calls, authority, input capture, actions, or Community access.
#pragma once
#include "llmp_menu.h"

namespace llmp_native {
struct TrainerUiRow { std::string title,detail; bool locked=false; };
enum class TrainerHitKind { None, Row, Back, Close, Up, Down };
struct TrainerHit {
    TrainerHitKind kind=TrainerHitKind::None;
    size_t index=0;
    bool operator==(const TrainerHit&)const=default;
};
struct TrainerUiBox {
    float x=0,y=0,w=0,h=0;
    bool contains(float px,float py)const noexcept {return std::isfinite(px)&&std::isfinite(py)&&px>=x&&px<x+w&&py>=y&&py<y+h;}
};
struct TrainerUiLayout {
    static constexpr size_t visible=7,text_budget=36;
    float x=.505f,y=.10f,w=.455f,h=.80f,openness=0;
    size_t count=0,first=0;
    static TrainerUiLayout make(size_t count,size_t cursor,size_t previousFirst,float openness) noexcept {
        TrainerUiLayout l{};l.openness=std::isfinite(openness)?std::clamp(openness,0.f,1.f):0.f;
        l.x+=(1.f-l.openness)*.035f;l.count=count;
        if(!count)return l;
        cursor=std::min(cursor,count-1);const auto lastFirst=count>visible?count-visible:0;
        l.first=std::min(previousFirst,lastFirst);
        if(cursor<l.first)l.first=cursor;
        if(cursor-l.first>=visible)l.first=cursor-visible+1;
        return l;
    }
    size_t shown()const noexcept{return std::min(visible,count-first);}
    TrainerUiBox row(size_t absolute)const noexcept{return {x+.020f,y+.204f+float(absolute-first)*.058f,w-.040f,.053f};}
    TrainerUiBox back()const noexcept{return{x+w-.130f,y+.024f,.057f,.044f};}
    TrainerUiBox close()const noexcept{return{x+w-.067f,y+.024f,.047f,.044f};}
    TrainerUiBox up()const noexcept{return{x+w-.118f,y+.719f,.049f,.047f};}
    TrainerUiBox down()const noexcept{return{x+w-.064f,y+.719f,.044f,.047f};}
    TrainerHit hit(float px,float py)const noexcept {
        if(openness<.97f||!std::isfinite(px)||!std::isfinite(py)||px<0||px>=1||py<0||py>=1)return {};
        if(back().contains(px,py))return{TrainerHitKind::Back};
        if(close().contains(px,py))return{TrainerHitKind::Close};
        if(first>0&&up().contains(px,py))return{TrainerHitKind::Up};
        if(first+shown()<count&&down().contains(px,py))return{TrainerHitKind::Down};
        for(size_t i=0;i<shown();++i)if(row(first+i).contains(px,py))return{TrainerHitKind::Row,first+i};
        return {};
    }
};
// A platform must prove focus, coordinates and game-input ownership before
// calling update with enabled=true. Press/release must hit the same presented
// control with identical caller-supplied page/row snapshot token. A held click
// on open/focus acquisition never arms; reset on close, page change or lost
// input ownership. The returned hit is only a UI intent, never permission.
struct TrainerMouse {
    bool sawRelease=false,wasDown=false;
    uint64_t pressedToken=0;
    TrainerHit pressed{};
    void reset()noexcept{sawRelease=wasDown=false;pressedToken=0;pressed={};}
    TrainerHit update(bool enabled,bool down,float x,float y,const TrainerUiLayout& presented,uint64_t token)noexcept {
        if(!enabled||!token){reset();return {};}
        const auto h=presented.hit(x,y);
        if(!down){
            const auto result=wasDown&&sawRelease&&pressedToken==token&&pressed==h?pressed:TrainerHit{};
            sawRelease=true;wasDown=false;pressed={};pressedToken=0;return result;
        }
        if(!wasDown&&sawRelease){pressed=h;pressedToken=token;}
        wasDown=true;return {};
    }
};
struct TrainerUi {
    template<class Rect,class Text> static void draw(Rect rect,Text text,const TrainerUiLayout& l,
        std::string page,std::string mode,std::string notice,const std::vector<TrainerUiRow>& rows,size_t cursor,
        bool open,bool mouseAvailable=false,float mouseX=-1.f,float mouseY=-1.f) {
        const float e=l.openness;
        if(e<=0)return;
        auto a=[&](float v){return unsigned(std::clamp(v*e,0.f,255.f));};
        auto box=[&](TrainerUiBox r,unsigned red,unsigned green,unsigned blue,float alpha=255){rect(r.x,r.y,r.w,r.h,red,green,blue,a(alpha));};
        auto label=[&](float x,float y,std::string value,float size,float width,unsigned r=245,unsigned g=245,unsigned b=241){
            auto f=F10Layout::fit(ui_text(std::move(value)),size,width);
            text(x,y,f.value,f.scale,r,g,b);
        };
        const float x=l.x,y=l.y,w=l.w,h=l.h;
        box({x-.004f,y-.004f,w+.008f,h+.008f},0,0,0,150);
        box({x,y,w,h},20,23,26,248);box({x,y,w,.005f},250,189,64);
        box({x+.012f,y+.012f,w-.024f,.100f},31,35,39);
        if(!open)return;
        label(x+.024f,y+.022f,"LIBERTYLINK  /  F4",.33f,w-.174f);
        label(x+.024f,y+.066f,std::move(mode),.21f,w-.050f,250,189,64);
        box(l.back(),mouseAvailable?42:32,mouseAvailable?47:35,mouseAvailable?51:38);box(l.close(),mouseAvailable?48:32,mouseAvailable?42:35,mouseAvailable?42:38);
        label(l.back().x+.006f,l.back().y+.014f,czech_ui()?"ZPET":"BACK",.18f,l.back().w-.012f,218,224,225);
        label(l.close().x+.01f,l.close().y+.012f,mouseAvailable?"X":"F4",.22f,l.close().w-.018f,253,208,208);
        label(x+.024f,y+.130f,std::move(page),.32f,w-.048f);
        label(x+.024f,y+.174f,czech_ui()?(mouseAvailable?"AKCE A NASTAVENI":"KLAVESNICE / MYS NEOVERENA"):(mouseAvailable?"ACTIONS & SETTINGS":"KEYBOARD / MOUSE UNVERIFIED"),.18f,w-.048f,145,155,164);
        const size_t count=std::min(l.count,rows.size());
        for(size_t i=l.first;i<count&&i-l.first<TrainerUiLayout::visible;++i){
            auto b=l.row(i);const auto& r=rows[i];
            box(b,i==cursor?39:28,i==cursor?57:32,i==cursor?47:36);
            if(i==cursor){box({b.x,b.y,.004f,b.h},50,204,120);box({b.x+b.w-.005f,b.y,.005f,b.h},50,204,120,190);}
            const float reserve=r.locked?.087f:.014f;
            label(b.x+.012f,b.y+.004f,r.title,.29f,b.w-reserve-.018f,r.locked?168:245,r.locked?174:245,r.locked?178:241);
            label(b.x+.012f,b.y+.028f,r.detail,.21f,b.w-reserve-.018f,i==cursor?211:154,i==cursor?230:165,i==cursor?218:174);
            if(r.locked){box({b.x+b.w-.080f,b.y+.011f,.069f,.032f},64,51,29);label(b.x+b.w-.074f,b.y+.019f,czech_ui()?"ZAMCENO":"LOCKED",.16f,.057f,250,189,64);}
        }
        box({x+.012f,y+.635f,w-.024f,.065f},28,32,36);
        label(x+.024f,y+.647f,notice.empty()?(czech_ui()?"Vyber akci; prava relace plati.":"Select an action; session rights still apply."):std::move(notice),.20f,w-.048f,234,189,103);
        auto counter=count?std::to_string(std::min(cursor,count-1)+1)+" / "+std::to_string(count):"0 / 0";
        label(x+.024f,y+.721f,counter,.19f,.070f,151,162,171);
        label(x+.100f,y+.721f,czech_ui()?(mouseAvailable?"KLIK  AKCE  /  F4  ZAVRIT":"SIPKY  /  ENTER  /  F4"): (mouseAvailable?"CLICK  ACTION  /  F4 CLOSE":"ARROWS / ENTER / F4"),.175f,w-.230f,203,214,220);
        label(x+.024f,y+.759f,czech_ui()?"BACKSPACE ZPET  /  LEVA PRAVA UPRAVA":"BACKSPACE BACK  /  LEFT RIGHT ADJUST",.17f,w-.048f,143,156,163);
        box(l.up(),mouseAvailable?42:32,mouseAvailable?47:35,mouseAvailable?51:38);box(l.down(),mouseAvailable?42:32,mouseAvailable?47:35,mouseAvailable?51:38);
        label(l.up().x+.014f,l.up().y+.013f,"^",.27f,l.up().w-.018f,l.first?250:113,l.first?189:116,l.first?64:120);
        label(l.down().x+.012f,l.down().y+.013f,"v",.27f,l.down().w-.017f,l.first+l.shown()<l.count?250:113,l.first+l.shown()<l.count?189:116,l.first+l.shown()<l.count?64:120);
        // A small explicit pointer is drawn only when the platform confirms
        // current safe mouse ownership and valid normalized coordinates.
        if(mouseAvailable&&std::isfinite(mouseX)&&std::isfinite(mouseY)&&mouseX>=.008f&&mouseX<=.982f&&mouseY>=.008f&&mouseY<=.982f){
            box({mouseX-.004f,mouseY-.004f,.010f,.010f},12,15,17);box({mouseX-.002f,mouseY-.002f,.006f,.006f},50,204,120);
        }
    }
};
}
