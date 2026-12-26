// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Fixture-only Community F10 presentation. No GTA hooks, network or effects.
#ifdef LLCT1_NATIVE_DOMAIN_FIXTURE
#include "community_native_domain.h"
#include <algorithm>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace llct1::domain::ui {
struct Keys {
    bool toggle{}, left{}, right{}, up{}, down{}, enter{}, back{};
};
struct Request {
    Key key{};
    Command command{};
};

class Menu {
    enum class Page {City, Jobs, Homes, Garages};
    enum class Action {Info, Refresh, Navigate, Confirm, Cancel, Submit};
    enum class State {Disconnected, Empty, Reading, Ready, Stale, Mutating, Failed, Reconnect};
    struct Row {
        std::string title, detail;
        Action action=Action::Info;
        Page destination=Page::City;
        Command command{};
        bool same(const Row& r) const {
            return action==r.action&&destination==r.destination&&command.op==r.command.op&&
                command.revision==r.command.revision&&command.id==r.command.id&&command.ownership==r.command.ownership&&title==r.title&&detail==r.detail;
        }
    };
    static constexpr std::uint64_t FreshMs=15000;
    static constexpr std::array<Op,5> reads{Op::Properties,Op::Catalog,Op::Activities,Op::Status,Op::Profile};
    std::optional<MenuState> core_;
    Key key_{};
    State state_=State::Disconnected;
    Page page_=Page::City;
    std::size_t cursor_=0, next_read_=0;
    std::optional<Request> outgoing_;
    std::optional<Command> pending_, confirming_;
    std::optional<Row> rendered_;
    bool visible_=false, cs_=false, confirmed_mutation_=false;
    std::uint64_t now_=0, refreshed_=0, refresh_started_=0;
    std::string notice_;

    std::string tr(const char* en,const char* cs) const {return cs_?cs:en;}
    static std::string id_name(const Id& id){return std::string(id.text());}
    static std::string clock(std::uint32_t ms) {
        const auto seconds=(ms+999)/1000;
        return std::to_string(seconds/60)+":"+(seconds%60<10?"0":"")+std::to_string(seconds%60);
    }
    std::string page_name(Page p) const {
        switch(p){
        case Page::City:return tr("OVERVIEW","PREHLED");
        case Page::Jobs:return tr("ACTIVITIES","AKTIVITY");
        case Page::Homes:return tr("APARTMENTS","APARTMANY");
        case Page::Garages:return tr("GARAGES","GARAZE");
        }
        return {};
    }
    std::string kind(Kind k) const {
        switch(k){
        case Kind::Taxi:return "Taxi";
        case Kind::Cargo:return tr("Cargo","Naklad");
        case Kind::Race:return tr("Race","Zavod");
        case Kind::CheckpointSprint:return tr("Checkpoint sprint","Sprint");
        }
        return {};
    }
    std::string ending(std::uint8_t end) const {
        switch(end){
        case 1:return tr("Sample gap","Chybi udaje");
        case 2:return tr("Time expired","Cas vyprsel");
        case 3:return tr("Not credited","Nezapocteno");
        case 4:return tr("Unsafe or stale data","Nebezpecne nebo stare udaje");
        case 5:return tr("Vehicle or role changed","Zmena vozidla nebo role");
        case 6:return tr("Movement discontinuity","Nespojity pohyb");
        case 7:return tr("Aborted","Zruseno");
        case 8:return tr("Adapter invalidated","Adapter neplatny");
        case 9:return tr("Disconnected","Odpojeno");
        case 10:return tr("Completed (server ledger)","Dokonceno (udaje serveru)");
        default:return tr("Unknown","Nezname");
        }
    }
    bool fresh() const {return state_==State::Ready&&now_>=refreshed_&&now_-refreshed_<FreshMs;}
    bool can_refresh() const {
        return core_&&core_->can_use()&&!pending_&&
            (state_==State::Empty||state_==State::Ready||state_==State::Stale||state_==State::Failed);
    }
    void clear_selection() {cursor_=0;rendered_.reset();confirming_.reset();}
    void poison(bool uncertain) {
        if(core_)core_->close();
        outgoing_.reset();pending_.reset();clear_selection();
        state_=State::Reconnect;
        notice_=uncertain?tr("Outcome unknown. Reconnect and refresh; no retry.","Vysledek neznamy. Pripoj se a obnov; bez opakovani.")
            :tr("Session lost. Reconnect to Community.","Relace ztracena. Pripoj se ke komunite.");
    }
    bool issue(Command c) {
        if(!core_||!core_->begin(c)){poison(property_mutation(c.op)||activity_mutation(c.op));return false;}
        rendered_.reset();
        pending_=c;
        outgoing_=Request{key_,c};
        return true;
    }
    void read_next() {
        if(next_read_==reads.size()){
            refreshed_=refresh_started_;state_=State::Ready;rendered_.reset();
            if(!fresh()){state_=State::Stale;clear_selection();
                notice_=confirmed_mutation_?tr("Confirmed, but refresh expired. Refresh again.","Potvrzeno, ale udaje zastaraly. Obnov znovu."):
                    tr("Refresh took too long. Refresh again.","Obnova trvala prilis dlouho. Obnov znovu.");
                confirmed_mutation_=false;return;
            }
            notice_=confirmed_mutation_?tr("Confirmed by server; new ledger loaded.","Potvrzeno serverem; nove udaje nacteny."):
                tr("Ledger refreshed.","Udaje obnoveny.");
            confirmed_mutation_=false;
            return;
        }
        issue(Command{reads[next_read_++]});
    }
    void start_refresh(bool confirmed=false) {
        clear_selection();state_=State::Reading;confirmed_mutation_=confirmed;next_read_=0;refresh_started_=now_;
        notice_=confirmed?tr("Confirmed. Refreshing ledger...","Potvrzeno. Obnovuji udaje..."):
            tr("Reading server ledger...","Nacitam udaje serveru...");
        read_next();
    }
    void update_time(std::uint64_t now) {
        if(now<now_&&core_&&core_->can_use()){
            poison(pending_&&(property_mutation(pending_->op)||activity_mutation(pending_->op)));
        }
        now_=now;
        if(state_==State::Ready&&!fresh()){
            state_=State::Stale;clear_selection();
            notice_=tr("Snapshot expired. Refresh before making changes.","Udaje zastaraly. Pred zmenou obnov.");
        }
    }
    std::string operation(Op op) const {
        switch(op){
        case Op::ClaimApartment:return tr("Claim virtual apartment","Ziskat virtualni apartman");
        case Op::ClaimGarage:return tr("Claim virtual garage","Ziskat virtualni garaz");
        case Op::ReleaseApartment:return tr("Release virtual apartment","Vzdat se virtualniho apartmanu");
        case Op::ReleaseGarage:return tr("Release virtual garage","Vzdat se virtualni garaze");
        case Op::TransferGarage:return tr("Transfer virtual garage","Presun virtualni garaze");
        case Op::Start:return tr("Request activity start","Pozadat o start aktivity");
        case Op::Abort:return tr("Request activity abort","Pozadat o ukonceni aktivity");
        default:return {};
        }
    }
    std::string target(const Command& c) const {
        if(!core_)return {};
        const auto* p=core_->properties();
        if(c.op==Op::ReleaseApartment&&p)return id_name(p->apartment.catalog);
        if(c.op==Op::ReleaseGarage&&p)return id_name(p->garage.catalog);
        if(c.op==Op::TransferGarage&&p)return id_name(p->garage.catalog)+" -> "+id_name(c.id);
        if(c.op==Op::Abort&&core_->activity())return id_name(core_->activity()->route);
        return id_name(c.id);
    }
    std::vector<Row> rows() const {
        std::vector<Row> r;
        const bool ready=fresh();
        auto info=[&](std::string title,std::string detail){r.push_back({std::move(title),std::move(detail)});};
        auto nav=[&](Page p,std::string title,std::string detail){r.push_back({std::move(title),std::move(detail),Action::Navigate,p});};
        auto mutate=[&](std::string title,std::string detail,bool enabled,Command cmd){
            r.push_back({std::move(title),std::move(detail),enabled&&ready?Action::Confirm:Action::Info,page_,cmd});
        };
        if(confirming_){
            const auto& c=*confirming_;
            info(operation(c.op),target(c));
            r.push_back({tr("Cancel","Zrusit"),tr("Keep current ledger","Ponechat soucasne udaje"),Action::Cancel});
            r.push_back({tr("Confirm request","Potvrdit pozadavek"),tr("One request to the server","Jeden pozadavek serveru"),
                ready?Action::Submit:Action::Info,page_,c});
            return r;
        }
        r.push_back({tr("Refresh server data","Obnovit udaje serveru"),
            can_refresh()?tr("Properties, activities and profile","Majetek, aktivity a profil"):tr("Unavailable while waiting or disconnected","Nedostupne pri cekani nebo odpojeni"),
            can_refresh()?Action::Refresh:Action::Info});
        if(!core_||!core_->can_use()||state_==State::Empty||state_==State::Reading||
            state_==State::Mutating||state_==State::Failed){
            info(tr("No current ledger","Zadne aktualni udaje"),tr("Wait for verified server data","Pockej na overene udaje serveru"));
            return r;
        }
        const auto* p=core_->properties();
        const auto* catalog=core_->catalog();
        const auto* a=core_->activity();
        const auto* routes=core_->routes();
        const auto* profile=core_->profile();
        if(!p||!catalog||!a||!routes||!profile){
            info(tr("Incomplete server data","Neuplne udaje serveru"),tr("Refresh required","Nutno obnovit"));return r;
        }
        if(page_==Page::City){
            nav(Page::Jobs,tr("Activities","Aktivity"),a->state==1?tr("Activity active","Aktivita probiha"):tr("Browse server routes","Prohlednout trasy serveru"));
            nav(Page::Homes,tr("Apartments","Apartmany"),p->apartment.present?id_name(p->apartment.catalog):tr("None owned","Zadny vlastneny"));
            nav(Page::Garages,tr("Garages","Garaze"),p->garage.present?id_name(p->garage.catalog):tr("None owned","Zadna vlastnena"));
            info(tr("Community points (virtual)","Komunitni body (virtualni)"),std::to_string(profile->points)+" / "+std::to_string(profile->completions)+tr(" completions"," dokonceni"));
            info(tr("Equal player access","Stejna prava hracu"),tr("No host privileges, trainer or story save","Bez prav hostitele, traineru a save pribehu"));
        }else if(page_==Page::Jobs){
            if(a->state==1){
                info(tr("Active activity","Aktivni aktivita"),kind(a->kind)+" / "+id_name(a->route));
                info(tr("Progress at last refresh","Prubeh pri posledni obnove"),
                    std::to_string(a->next)+"/"+std::to_string(a->checkpoints)+tr(" checkpoints / "," kontrolnich bodu / ")+clock(a->time_ms));
                mutate(tr("Abort activity","Ukoncit aktivitu"),tr("Requires confirmation","Vyzaduje potvrzeni"),true,Command{Op::Abort});
            }else if(a->state==2){
                info(tr("Last result","Posledni vysledek"),ending(a->end));
                if(a->end==10)info(id_name(a->route),std::to_string(a->display_points)+tr(" ledger points / "," bodu / ")+clock(a->time_ms));
            }else info(tr("No active activity","Zadna aktivni aktivita"),tr("Choose a route below","Vyber trasu nize"));
            if(!routes->count)info(tr("No routes provided","Zadne trasy"),tr("Server catalog is empty","Katalog serveru je prazdny"));
            for(unsigned i=0;i<routes->count;++i){
                const auto& route=routes->values[i];
                Command c{Op::Start,0,route.id};
                std::string detail=kind(route.kind)+" / "+clock(route.limit_ms)+" / "+
                    std::to_string(route.checkpoints)+tr(" checkpoints / "," kontrolnich bodu / ")+
                    std::to_string(route.display_points)+tr(" ledger pts"," bodu v evidenci");
                if(a->state==1)detail=tr("Locked while an activity runs","Uzamceno behem aktivity");
                mutate(id_name(route.id),std::move(detail),a->state!=1,c);
                // Descriptive ledger points only; no reward or completion command.
            }
        }else{
            const bool home=page_==Page::Homes;
            const auto& owned=home?p->apartment:p->garage;
            const auto& group=home?catalog->apartments:catalog->garages;
            if(owned.present){
                info(tr("Your virtual property","Tvuj virtualni majetek"),id_name(owned.catalog));
                if(!home)info(tr("Virtual vehicle ledger","Evidence virtualnich vozidel"),
                    owned.capacity?std::to_string(p->virtual_vehicle_count)+"/"+std::to_string(owned.capacity)+tr(" slots"," mist"):
                    std::to_string(p->virtual_vehicle_count)+tr(" / retired catalog garage"," / vyrazena garaz"));
                const bool can_release=home||p->virtual_vehicle_count==0;
                mutate(home?tr("Release apartment","Vzdat se apartmanu"):tr("Release garage","Vzdat se garaze"),
                    can_release?tr("Requires confirmation. Ledger only.","Vyzaduje potvrzeni. Jen evidence."):
                    tr("Retains vehicles; choose suitable transfer below.","Zachovej vozidla; vyber vhodny presun nize."),
                    can_release&&p->revision<MaxRevision,{home?Op::ReleaseApartment:Op::ReleaseGarage,p->revision,owned.ownership});
            }else info(tr("No virtual property","Zadny virtualni majetek"),tr("Choose one available entry","Vyber dostupnou polozku"));
            if(!group.count)info(tr("No catalog entries","Zadne polozky katalogu"),tr("Ask the server operator","Obrat se na provozovatele serveru"));
            for(unsigned i=0;i<group.count;++i){
                const auto& item=group.items[i];
                const bool transfer=!home&&owned.present&&owned.catalog!=item.id&&item.available;
                const bool capacity_ok=item.capacity>=p->virtual_vehicle_count;
                std::string detail=owned.present&&owned.catalog==item.id?tr("Owned by you","Tvoje vlastnictvi"):
                    !item.available?tr("Unavailable","Nedostupne"):transfer?
                    (capacity_ok?tr("Transfer / keep virtual vehicles","Presun / zachovej virtualni vozidla"):
                    tr("Insufficient capacity","Nedostatecna kapacita")):
                    owned.present?tr("Release current property first","Nejprve se vzdej stavajiciho majetku"):
                    tr("Available / virtual claim","Dostupne / virtualni narok");
                if(!home)detail+=" / "+std::to_string(item.capacity)+tr(" slots"," mist");
                Command c{transfer?Op::TransferGarage:home?Op::ClaimApartment:Op::ClaimGarage,p->revision,item.id};
                if(transfer)c.ownership=owned.ownership;
                mutate(id_name(item.id),std::move(detail),item.available&&(!owned.present||(transfer&&capacity_ok))&&p->revision<MaxRevision,c);
            }
        }
        return r;
    }
    void activate(const Row& row) {
        switch(row.action){
        case Action::Refresh:if(can_refresh())start_refresh();break;
        case Action::Navigate:page_=row.destination;clear_selection();break;
        case Action::Confirm:if(fresh()){confirming_=row.command;cursor_=1;rendered_.reset();}break;
        case Action::Cancel:clear_selection();break;
        case Action::Submit:
            if(fresh()&&confirming_){
                const auto c=*confirming_;clear_selection();state_=State::Mutating;
                notice_=tr("Waiting for server confirmation...","Cekam na potvrzeni serveru...");
                issue(c);
            }
            break;
        case Action::Info:break;
        }
    }
public:
    explicit Menu(bool czech=false):cs_(czech){}
    // Admission is explicitly supplied by fixture transport, never inferred from LAN.
    bool admit(Key key,std::uint64_t now) {
        if(!key.valid()||(key_.valid()&&key.epoch==key_.epoch&&key.generation<=key_.generation))return false;
        update_time(now);
        if(core_)core_->close();
        key_=key;core_.emplace(key);outgoing_.reset();pending_.reset();clear_selection();
        state_=State::Empty;confirmed_mutation_=false;page_=Page::City;now_=now;
        notice_=tr("New Community admission. Refresh to continue.","Nova komunitni relace. Obnov udaje.");
        if(visible_)start_refresh();
        return true;
    }
    void disconnect(Key key) {
        if(key==key_&&core_&&core_->can_use())
            poison(pending_&&(property_mutation(pending_->op)||activity_mutation(pending_->op)));
    }
    std::optional<Request> take_command() {
        auto result=outgoing_;outgoing_.reset();return result;
    }
    // Owning fixture must call disconnect on timeout, send failure or P/T loss.
    // Ignore stale transport callbacks, but malformed replies from current admission close it.
    bool accept(Key key,std::span<const std::uint8_t> body,std::uint64_t now) {
        if(key!=key_||!core_||!core_->can_use())return false;
        update_time(now);
        if(!core_->can_use())return false;
        const auto c=pending_;
        const bool mutation=c&&(property_mutation(c->op)||activity_mutation(c->op));
        Status status{};
        if(!c||outgoing_||!core_->accept(body,status)){poison(mutation);return false;}
        pending_.reset();rendered_.reset();
        if(status!=Status::Ok){
            if(mutation&&status==Status::Unavailable){poison(true);return false;}
            state_=State::Failed;clear_selection();
            switch(status){
            case Status::Conflict:notice_=tr("Conflict. Refresh; review before any new request.","Konflikt. Obnov a zkontroluj pred novym pozadavkem.");break;
            case Status::Denied:notice_=tr("Server denied request. Refresh required.","Server zamitl pozadavek. Nutno obnovit.");break;
            case Status::RateLimited:notice_=tr("Rate limited. Wait, then refresh.","Limit pozadavku. Pockej a obnov.");break;
            default:notice_=tr("Server request failed. Refresh required.","Pozadavek selhal. Nutno obnovit.");break;
            }
            return true;
        }
        if(mutation)start_refresh(true);
        else if(state_==State::Reading)read_next();
        else{poison(false);return false;}
        return true;
    }
    bool visible() const {return visible_;}
    // Rect left/top/width/height/RGBA; text left/top/string/scale/RGB:
    // identical callback convention to the existing shared F10 draw adapter.
    template<class Rect,class Text>
    void frame(std::uint64_t now,Keys keys,Rect rect,Text text) {
        update_time(now);
        if(keys.toggle){
            visible_=!visible_;clear_selection();
            if(visible_&&can_refresh())start_refresh();
            if(!visible_)return;
            keys={};
        }
        if(!visible_)return;
        if(keys.back){
            if(confirming_)clear_selection();
            else if(page_!=Page::City){page_=Page::City;clear_selection();}
            else{visible_=false;clear_selection();return;}
        }else if(!confirming_&&(keys.left!=keys.right)){
            const unsigned i=static_cast<unsigned>(page_);
            page_=static_cast<Page>((i+(keys.right?1u:3u))%4);clear_selection();
        }else{
            auto current=rows();
            cursor_=std::min(cursor_,current.size()-1);
            if(keys.up!=keys.down){
                cursor_=(cursor_+(keys.down?1:current.size()-1))%current.size();
                rendered_.reset();
            }else if(keys.enter&&!keys.left&&!keys.right){
                const auto& row=current[cursor_];
                if(rendered_&&rendered_->same(row))activate(row);
            }
        }
        auto current=rows();
        cursor_=std::min(cursor_,current.size()-1);
        constexpr float x=.10f,y=.065f,w=.80f,h=.87f;
        constexpr unsigned green_r=89,green_g=218,green_b=159;
        auto label=[&](float px,float py,const std::string& value,float scale,unsigned r=229,unsigned g=233,unsigned b=232){text(px,py,value,scale,r,g,b);};
        rect(x-.007f,y-.008f,w+.014f,h+.016f,0,0,0,157);
        rect(x,y,w,h,17,21,24,249);rect(x,y,w,.005f,green_r,green_g,green_b,255);
        rect(x+.02f,y+.024f,.007f,.068f,green_r,green_g,green_b,255);
        label(x+.04f,y+.018f,"LIBERTYLINK / COMMUNITY",.41f);
        label(x+.04f,y+.072f,tr("FREEROAM   /   NO STORY   /   EQUAL ACCESS","FREEROAM   /   BEZ PRIBEHU   /   STEJNA PRAVA"),.22f,163,177,172);
        rect(x+.565f,y+.025f,.210f,.066f,28,40,35,255);
        label(x+.575f,y+.037f,tr("FIXTURE ONLY","POUZE TEST"),.24f,green_r,green_g,green_b);
        label(x+.575f,y+.065f,tr("Not live gameplay","Bez zive hry"),.18f,176,185,183);
        const float tw=.179f;
        for(unsigned i=0;i<4;++i){
            float tx=x+.024f+float(i)*(tw+.012f);
            const bool selected=static_cast<unsigned>(page_)==i;
            rect(tx,y+.119f,tw,.05f,selected?31:28,selected?57:33,selected?45:37,255);
            if(selected)rect(tx,y+.165f,tw,.004f,green_r,green_g,green_b,255);
            label(tx+.010f,y+.135f,page_name(static_cast<Page>(i)),.26f,selected?green_r:175,selected?green_g:183,selected?green_b:186);
        }
        label(x+.025f,y+.194f,confirming_?tr("REVIEW REQUEST","KONTROLA POZADAVKU"):page_name(page_),.32f,green_r,green_g,green_b);
        std::string state;
        switch(state_){
        case State::Ready:state=tr("Server snapshot / ","Udaje serveru / ")+std::to_string((now_-refreshed_)/1000)+"s";break;
        case State::Stale:state=tr("Expired snapshot","Zastarale udaje");break;
        case State::Reading:state=tr("Loading server data","Nacitam udaje");break;
        case State::Mutating:state=tr("Request pending","Pozadavek ceka");break;
        case State::Empty:state=tr("Refresh required","Nutno obnovit");break;
        case State::Failed:state=tr("Server rejected request","Pozadavek zamitnut");break;
        case State::Reconnect:state=tr("Reconnect required","Nutno znovu pripojit");break;
        case State::Disconnected:state=tr("No Community session","Zadna komunitni relace");break;
        }
        label(x+.438f,y+.201f,state,.24f,fresh()?green_r:237,fresh()?green_g:183,fresh()?green_b:101);
        constexpr std::size_t visible=7;
        const std::size_t first=cursor_>=visible?cursor_-visible+1:0;
        for(std::size_t i=first;i<current.size()&&i<first+visible;++i){
            const auto& row=current[i];const bool selected=i==cursor_;
            const bool enabled=row.action!=Action::Info;
            const float ry=y+.252f+.061f*float(i-first);
            rect(x+.024f,ry,w-.048f,.055f,selected?34:26,selected?55:32,selected?46:37,255);
            if(selected)rect(x+.024f,ry,.005f,.055f,green_r,green_g,green_b,255);
            label(x+.042f,ry+.004f,row.title,row.title.size()>36?.24f:.295f,enabled?235:180,enabled?240:187,enabled?237:184);
            label(x+.042f,ry+.030f,row.detail,row.detail.size()>60?.19f:.218f,161,174,170);
            if(selected)label(x+.675f,ry+.017f,enabled?"ENTER":"INFO",.22f,enabled?green_r:156,enabled?green_g:171,enabled?green_b:165);
        }
        if(!notice_.empty())label(x+.025f,y+.702f,notice_,.21f,237,183,101);
        rect(x+.024f,y+.747f,w-.048f,.002f,64,77,74,255);
        label(x+.025f,y+.765f,tr("LEFT/RIGHT TABS   UP/DOWN SELECT   ENTER OPEN   BACKSPACE BACK","VLEVO/VPRAVO ZALOZKY   NAHORU/DOLU VYBER   ENTER OTEVRIT   BACKSPACE ZPET"),.20f,180,191,187);
        label(x+.025f,y+.81f,tr("F10 CLOSE  /  VIRTUAL LEDGER ONLY - NO GTA EFFECTS","F10 ZAVRIT  /  JEN VIRTUALNI EVIDENCE - BEZ EFEKTU GTA"),.22f,green_r,green_g,green_b);
        label(x+.698f,y+.765f,std::to_string(cursor_+1)+"/"+std::to_string(current.size()),.205f,180,191,187);
        rendered_=current[cursor_];
    }
};
} // namespace llct1::domain::ui
#endif

