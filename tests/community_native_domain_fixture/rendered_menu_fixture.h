// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Shared no-game rendered F10 fixture; real platform-specific IPC owners are
// supplied by tests. Not included by any production build.
#ifndef LLCT1_NATIVE_DOMAIN_FIXTURE
#error This header is only for the explicit disposable domain fixture.
#endif
#include "../../game-client/community_menu.h"
#include <cassert>
#include <chrono>
namespace llct1::domain::rendered_fixture {
// Exercise the actual C++ draw/menu path over real IPC and TLS. No game
// calls, no fabricated domain replies, no access to account credentials.
template<class Client> struct RenderedDriver {
    Client& client;
    ui::Menu menu;
    std::vector<std::string> labels;
    explicit RenderedDriver(Client& c):client(c){}
    static std::uint64_t clock(){
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void draw(ui::Keys keys={}){
        labels.clear();
        menu.frame(clock(),keys,
            [](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
                assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1.001f&&y+h<=1.001f&&r<=255&&g<=255&&b<=255&&a<=255);
            },[&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){
                assert(x>=0&&y>=0&&x<1&&y<1&&scale>0&&r<=255&&g<=255&&b<=255);labels.push_back(value);
            });
    }
    bool seen(std::string_view text)const{
        return std::any_of(labels.begin(),labels.end(),[&](const auto& label){return label.find(text)!=std::string::npos;});
    }
    void none(){assert(!menu.take_command());}
    void down(unsigned n){for(unsigned i=0;i<n;++i)draw({.down=true});}
    void enter(){draw({.enter=true});}
    Reply request(Op expected,Status want=Status::Ok,std::string_view id={},std::uint64_t revision=0,std::string_view ownership={}){
        const auto out=menu.take_command();assert(out&&out->key==client.key&&out->command.op==expected);
        assert(out->command.revision==revision&&out->command.id.text()==id&&out->command.ownership.text()==ownership);
        none();
        std::vector<std::uint8_t> frame;
        Status status{};Reply reply{};
        assert(client.domain(out->command,status,reply,frame)&&status==want);
        assert(menu.accept(client.key,frame,clock()));
        return reply;
    }
    Properties refresh(){
        const auto state=request(Op::Properties).properties;
        request(Op::Catalog);request(Op::Activities);
        assert(request(Op::Status).activity.state==0);
        const auto profile=request(Op::Profile).profile;
        assert(profile.points==0&&profile.completions==0);
        none();draw();assert(seen("FIXTURE ONLY"));
        if(state.apartment.present)assert(!seen(state.apartment.ownership.text()));
        if(state.garage.present)assert(!seen(state.garage.ownership.text()));
        return state;
    }
    void confirm(std::string_view expected){
        enter();none();assert(seen("REVIEW REQUEST")&&seen(expected));
        down(1);enter();
    }
};
template<class Client> bool rendered_flow(Client& client){
    RenderedDriver d(client);
    d.draw({.toggle=true});d.none();assert(d.seen("No Community session"));
    assert(d.menu.admit(client.key,d.clock()));
    auto state=d.refresh();assert(state.revision==0&&!state.apartment.present&&!state.garage.present&&d.seen("Equal player access"));
    d.down(2);d.enter();assert(d.seen("APARTMENTS")&&d.seen("unit-b"));
    d.down(3);d.confirm("Claim virtual apartment");
    const auto claimed=d.request(Op::ClaimApartment,Status::Ok,"unit-b",0).properties;
    state=d.refresh();assert(state.revision==1&&state.apartment.catalog.text()=="unit-b"&&state.apartment.ownership==claimed.apartment.ownership);
    assert(d.seen("Your virtual property"));
    d.down(2);d.confirm("Release virtual apartment");
    d.request(Op::ReleaseApartment,Status::Ok,state.apartment.ownership.text(),1);
    state=d.refresh();assert(state.revision==2&&!state.apartment.present);
    d.draw({.back=true});d.down(3);d.enter();assert(d.seen("GARAGES")&&d.seen("garage-a"));
    d.down(2);d.confirm("Claim virtual garage");
    d.request(Op::ClaimGarage,Status::Ok,"garage-a",2);
    state=d.refresh();assert(state.revision==3&&state.garage.catalog.text()=="garage-a");
    d.down(5);d.confirm("Transfer virtual garage");
    const auto prior=state.garage.ownership;
    d.request(Op::TransferGarage,Status::Ok,"garage-b",3,prior.text());
    state=d.refresh();assert(state.revision==4&&state.garage.catalog.text()=="garage-b"&&state.garage.ownership!=prior);
    d.down(3);d.confirm("Release virtual garage");
    d.request(Op::ReleaseGarage,Status::Ok,state.garage.ownership.text(),4);
    state=d.refresh();assert(state.revision==5&&!state.garage.present);
    d.draw({.back=true});d.down(1);d.enter();assert(d.seen("ACTIVITIES")&&d.seen("test-taxi"));
    d.down(2);d.confirm("Request activity start");
    d.request(Op::Start,Status::Conflict,"test-taxi"); // no verified real-game evidence
    d.draw();assert(d.seen("Conflict"));d.none();
    // Explicit user refresh, zero virtual points and no running job.
    d.enter();state=d.refresh();assert(state.revision==5&&!state.apartment.present&&!state.garage.present);
    d.menu.disconnect(client.key);d.draw();d.none();assert(d.seen("Session lost"));
    return client.quit();
}
} // namespace llct1::domain::rendered_fixture
