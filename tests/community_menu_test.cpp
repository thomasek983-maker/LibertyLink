// SPDX-License-Identifier: GPL-3.0-only
#define LLCT1_NATIVE_DOMAIN_FIXTURE
#include "../game-client/community_menu.h"
#include <cassert>
#include <iostream>
using namespace llct1::domain;
using namespace llct1::domain::ui;
using Bytes=std::vector<std::uint8_t>;

static void be(Bytes& b,std::uint64_t n,unsigned count){
    for(unsigned i=count;i>0;--i)b.push_back(static_cast<std::uint8_t>(n>>(8*(i-1))));
}
static void id(Bytes& b,std::string_view s){
    b.push_back(static_cast<std::uint8_t>(s.size()));b.insert(b.end(),s.begin(),s.end());
}
static Bytes frame(Key key,Op op,Status status,Bytes body={}){
    Bytes b{'d',static_cast<std::uint8_t>(op)};
    be(b,static_cast<unsigned>(status),2);be(b,body.size(),2);
    b.insert(b.end(),key.epoch.begin(),key.epoch.end());be(b,key.generation,8);
    b.insert(b.end(),body.begin(),body.end());return b;
}
constexpr std::string_view ownership="0123456789abcdef0123456789abcdef";
static Bytes property(std::uint64_t revision,bool apartment=false,bool garage=false,std::uint8_t vehicles=2,
    std::string_view garageId="dukes-garage",std::string_view garageOwner=ownership,std::uint8_t capacity=4){
    Bytes b;be(b,revision,8);b.push_back(apartment);
    if(apartment){id(b,"broker-loft");id(b,ownership);}
    b.push_back(garage);if(garage){id(b,garageId);id(b,garageOwner);b.push_back(capacity);}
    b.push_back(garage?vehicles:0);return b;
}
static Bytes catalog(bool occupied=false){
    Bytes b;be(b,2,2);id(b,"broker-loft");b.push_back(!occupied);
    id(b,"occupied-flat");b.push_back(0);
    be(b,1,2);id(b,"dukes-garage");b.push_back(1);b.push_back(4);
    be(b,1,2);id(b,"comet");return b;
}
static Bytes routes(){
    Bytes b;be(b,2,2);
    for(unsigned i=0;i<2;++i){
        id(b,i==0?"broker-taxi":"airport-race");b.push_back(i==0?1:3);
        be(b,120000,4);be(b,150,4);b.push_back(4);
    }
    return b;
}
static Bytes status(bool active=false){
    Bytes b{static_cast<std::uint8_t>(active)};
    if(active){id(b,"broker-taxi");b.push_back(1);b.push_back(1);b.push_back(4);be(b,90000,4);}
    return b;
}
static Bytes profile(){Bytes b;be(b,250,4);be(b,2,2);be(b,1,2);return b;}

struct Driver {
    Menu menu;
    std::uint64_t time=1000;
    std::vector<std::string> labels;
    unsigned rects{};
    explicit Driver(bool cs=false):menu(cs){}
    void draw(Keys keys={}){
        labels.clear();rects=0;
        menu.frame(time++,keys,
            [&](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
                assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1.001f&&y+h<=1.001f);
                assert(r<=255&&g<=255&&b<=255&&a<=255);++rects;
            },
            [&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){
                assert(x>=0&&y>=0&&x<1&&y<1&&scale>0&&r<=255&&g<=255&&b<=255);
                labels.push_back(value);
            });
    }
    bool seen(std::string_view s)const{
        for(const auto& label:labels)if(label.find(s)!=std::string::npos)return true;
        return false;
    }
    Request take(Op op,const Key& key){
        auto r=menu.take_command();assert(r&&r->key==key&&r->command.op==op);
        WireCommand w{};assert(encode(r->command,w));
        assert(!menu.take_command());return *r;
    }
    void none(){assert(!menu.take_command());}
    void ok(Key key,Op op,Bytes payload){
        assert(menu.accept(key,frame(key,op,Status::Ok,std::move(payload)),time++));
    }
    void refresh(Key key,std::uint64_t rev,bool apartment=false,bool garage=false,bool active=false,std::uint8_t vehicles=2){
        take(Op::Properties,key);ok(key,Op::Properties,property(rev,apartment,garage,vehicles));
        take(Op::Catalog,key);ok(key,Op::Catalog,catalog(apartment));
        take(Op::Activities,key);ok(key,Op::Activities,routes());
        take(Op::Status,key);ok(key,Op::Status,status(active));
        take(Op::Profile,key);ok(key,Op::Profile,profile());none();draw();
    }
    void down(unsigned n){for(unsigned i=0;i<n;++i)draw(Keys{.down=true});}
    void enter(){draw(Keys{.enter=true});}
};
int main(){
    Key k{};k.epoch[0]=7;k.generation=1;
    Driver d;
    d.draw(Keys{.toggle=true});assert(d.seen("No Community session")&&d.seen("FIXTURE ONLY"));d.none();
    assert(d.menu.admit(k,d.time++));assert(!d.menu.admit(k,d.time++));
    d.draw();assert(d.seen("Loading server data")&&d.rects>10);
    d.refresh(k,4);
    assert(d.seen("Equal player access")&&d.seen("250")&&d.seen("No host privileges"));
    // Overview -> apartment through rendered navigation, not an arbitrary command.
    d.down(2);d.enter();assert(d.seen("APARTMENTS")&&d.seen("occupied-flat"));
    // Occupied row has no action. A simultaneous move+Enter cannot submit a new row.
    d.down(3);d.enter();d.none();assert(d.seen("Unavailable"));
    d.draw(Keys{.up=true,.enter=true});d.none();
    d.enter();assert(d.seen("REVIEW REQUEST")&&d.seen("Claim virtual apartment"));
    d.enter(); // default is Cancel
    d.none();assert(!d.seen("REVIEW REQUEST"));
    d.down(2);d.enter();assert(d.seen("REVIEW REQUEST"));
    d.down(1);d.enter();
    auto claim=d.take(Op::ClaimApartment,k);
    assert(claim.command.id.text()=="broker-loft"&&claim.command.revision==4);
    d.enter();d.none();assert(d.seen("Request pending"));
    d.ok(k,Op::ClaimApartment,property(5,true));d.refresh(k,5,true);
    assert(d.seen("Your virtual property")&&d.seen("Confirmed by server")&&!d.seen(ownership));
    // Release submits ownership ID from authoritative data, never displayed or typed.
    d.down(2);d.enter();d.down(1);d.enter();
    auto release=d.take(Op::ReleaseApartment,k);
    assert(release.command.id.text()==ownership&&release.command.revision==5);
    // Lost reply or disconnect: no retries, don't reuse old generation.
    d.menu.disconnect(k);d.draw();assert(d.seen("Outcome unknown")&&!d.seen(ownership));
    d.enter();d.none();assert(!d.menu.admit(k,d.time++));
    assert(!d.menu.accept(k,frame(k,Op::ReleaseApartment,Status::Ok,property(6)),d.time++));
    Key next=k;++next.generation;assert(d.menu.admit(next,d.time++));
    // Late old-generation callback cannot close new generation or update its view.
    assert(!d.menu.accept(k,frame(k,Op::ReleaseApartment,Status::Ok,property(6)),d.time++));
    d.refresh(next,6,false,true);
    d.down(3);d.enter();assert(d.seen("GARAGES")&&d.seen("2/4 slots")&&d.seen("dukes-garage"));
    d.down(3);d.enter();d.none();assert(!d.seen("REVIEW REQUEST")); // nonempty garage cannot be released
    d.draw(Keys{.back=true});d.down(3);d.enter(); // return to garage page
    // Re-read a synthetic empty garage before exercising release freshness.
    d.enter();d.refresh(next,6,false,true,false,0);
    // Freshness expires even in confirmation; Enter cannot submit old revision.
    d.down(3);d.enter();assert(d.seen("REVIEW REQUEST"));
    d.down(1);d.time+=15000;d.enter();d.none();assert(d.seen("Expired snapshot"));
    d.enter();d.take(Op::Properties,next);d.ok(next,Op::Properties,property(7,false,true));
    d.take(Op::Catalog,next);d.ok(next,Op::Catalog,catalog());
    d.take(Op::Activities,next);d.ok(next,Op::Activities,routes());
    d.take(Op::Status,next);d.ok(next,Op::Status,status());
    d.take(Op::Profile,next);d.ok(next,Op::Profile,profile());d.draw();
    d.draw(Keys{.back=true});d.down(1);d.enter();assert(d.seen("No active activity"));
    d.down(2);d.enter();d.down(1);d.enter();
    assert(d.take(Op::Start,next).command.id.text()=="broker-taxi");
    d.ok(next,Op::Start,status(true));d.refresh(next,7,false,true,true);
    assert(d.seen("Active activity")&&d.seen("1/4 checkpoints / 1:30")&&d.seen("Locked while an activity runs"));
    d.down(4);d.enter();d.none(); // no second start while active
    d.draw(Keys{.up=true});d.enter();d.down(1);d.enter();d.take(Op::Abort,next);
    assert(d.menu.accept(next,frame(next,Op::Abort,Status::Conflict),d.time++));
    d.draw();assert(d.seen("Conflict"));d.none();
    // Explicit refresh is the only recovery after definitive conflict.
    d.enter();d.refresh(next,7,false,true,true);
    d.down(3);d.enter();d.down(1);d.enter();d.take(Op::Abort,next);
    assert(!d.menu.accept(next,frame(next,Op::Abort,Status::Unavailable),d.time++));
    d.draw();assert(d.seen("Outcome unknown"));d.none();

    // Garage claim and release use the typed catalog/ownership IDs and revisions.
    Driver garage;
    assert(garage.menu.admit(k,garage.time++));
    garage.draw(Keys{.toggle=true});garage.refresh(k,12);
    garage.draw(Keys{.left=true}); // overview wraps to garages
    garage.down(2);garage.enter();garage.down(1);garage.enter();
    auto garage_claim=garage.take(Op::ClaimGarage,k);
    assert(garage_claim.command.revision==12&&garage_claim.command.id.text()=="dukes-garage");
    // Hiding the menu during the request does not cause retransmission or confirmation.
    garage.draw(Keys{.toggle=true});garage.none();
    garage.draw(Keys{.toggle=true});garage.none();assert(garage.seen("Request pending"));
    garage.ok(k,Op::ClaimGarage,property(13,false,true,0));garage.refresh(k,13,false,true,false,0);
    garage.down(3);garage.enter();garage.down(1);garage.enter();
    auto garage_release=garage.take(Op::ReleaseGarage,k);
    assert(garage_release.command.revision==13&&garage_release.command.id.text()==ownership);
    garage.ok(k,Op::ReleaseGarage,property(14));garage.refresh(k,14);
    assert(garage.seen("No virtual property")&&!garage.seen(ownership));

    // A retired/nonempty garage can move only to a suitable available unit,
    // with explicit confirmation and no old ownership token displayed.
    constexpr std::string_view newerOwner="fedcba9876543210fedcba9876543210";
    Driver move;
    assert(move.menu.admit(k,move.time++));move.draw(Keys{.toggle=true});
    move.take(Op::Properties,k);move.ok(k,Op::Properties,property(22,false,true,2,"retired-garage",ownership,0));
    Bytes replacements;be(replacements,0,2);be(replacements,3,2);
    id(replacements,"tiny");replacements.push_back(1);replacements.push_back(1);
    id(replacements,"busy");replacements.push_back(0);replacements.push_back(3);
    id(replacements,"replacement");replacements.push_back(1);replacements.push_back(3);
    be(replacements,0,2);
    move.take(Op::Catalog,k);move.ok(k,Op::Catalog,replacements);
    move.take(Op::Activities,k);move.ok(k,Op::Activities,routes());
    move.take(Op::Status,k);move.ok(k,Op::Status,status());
    move.take(Op::Profile,k);move.ok(k,Op::Profile,profile());move.draw();
    move.draw(Keys{.left=true});
    assert(move.seen("retired catalog garage")&&move.seen("Insufficient capacity")&&!move.seen(ownership));
    move.down(4);move.enter();move.none();assert(!move.seen("REVIEW REQUEST")); // too small
    move.down(1);move.enter();move.none(); // occupied
    move.down(1);move.enter();assert(move.seen("Transfer virtual garage")&&move.seen("retired-garage -> replacement"));
    move.enter();move.none(); // default Cancel
    move.down(6);move.enter();move.down(1);move.enter();
    const auto transfer=move.take(Op::TransferGarage,k);
    assert(transfer.command.revision==22&&transfer.command.id.text()=="replacement"&&transfer.command.ownership.text()==ownership);
    // Changed count must poison even a syntactically valid successful response.
    assert(!move.menu.accept(k,frame(k,Op::TransferGarage,Status::Ok,property(23,false,true,1,"replacement",newerOwner,3)),move.time++));
    move.draw();assert(move.seen("Outcome unknown")&&!move.seen(ownership));move.none();

    // Large catalogs are scrollable; only visible draw callbacks stay on-screen.
    Driver large;
    assert(large.menu.admit(k,large.time++));large.draw(Keys{.toggle=true});
    large.take(Op::Properties,k);large.ok(k,Op::Properties,property(0));
    Bytes many;be(many,128,2);
    for(int i=0;i<128;++i){id(many,"flat-"+std::to_string(i));many.push_back(1);}
    be(many,0,2);be(many,0,2);
    large.take(Op::Catalog,k);large.ok(k,Op::Catalog,std::move(many));
    large.take(Op::Activities,k);large.ok(k,Op::Activities,routes());
    large.take(Op::Status,k);large.ok(k,Op::Status,status());
    large.take(Op::Profile,k);large.ok(k,Op::Profile,profile());large.draw();
    large.down(2);large.enter();large.down(129);
    assert(large.seen("flat-127")&&large.seen("130/130")&&!large.seen("flat-0"));
    large.enter();assert(large.seen("flat-127")&&large.seen("REVIEW REQUEST"));
    large.down(1);large.enter();
    assert(large.take(Op::ClaimApartment,k).command.id.text()=="flat-127");
    // A success-shaped reply with the wrong claimed property cannot resolve a mutation.
    assert(!large.menu.accept(k,frame(k,Op::ClaimApartment,Status::Ok,property(1,true)),large.time++));
    large.draw();assert(large.seen("Outcome unknown"));large.none();

    // The oldest read determines snapshot age, not just the final reply.
    Driver slow;
    assert(slow.menu.admit(k,slow.time++));slow.draw(Keys{.toggle=true});
    slow.take(Op::Properties,k);slow.ok(k,Op::Properties,property(0));
    slow.time+=15000;
    slow.take(Op::Catalog,k);slow.ok(k,Op::Catalog,catalog());
    slow.take(Op::Activities,k);slow.ok(k,Op::Activities,routes());
    slow.take(Op::Status,k);slow.ok(k,Op::Status,status());
    slow.take(Op::Profile,k);slow.ok(k,Op::Profile,profile());slow.draw();
    assert(slow.seen("Expired snapshot")&&slow.seen("Refresh took too long"));slow.none();

    Driver malformed;
    assert(malformed.menu.admit(k,malformed.time++));
    malformed.draw(Keys{.toggle=true});malformed.take(Op::Properties,k);
    auto forged=frame(next,Op::Properties,Status::Ok,property(0));
    assert(!malformed.menu.accept(k,forged,malformed.time++));malformed.draw();
    assert(malformed.seen("Reconnect required"));malformed.none();
    Driver localized(true);
    localized.draw(Keys{.toggle=true});assert(localized.seen("POUZE TEST")&&localized.seen("Zadna komunitni relace"));
    assert(localized.menu.admit(k,localized.time++));localized.refresh(k,0);
    assert(localized.seen("Stejna prava hracu")&&localized.seen("Komunitni body"));
    localized.draw(Keys{.toggle=true});assert(!localized.menu.visible()&&localized.labels.empty());localized.none();
    std::cout<<"Community F10 fixture: rendered navigation, five typed reads, claim/release, start/abort, stale/uncertain/generation guards passed\n";
}

