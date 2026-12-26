// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace llct1::domain {
constexpr std::size_t MaxCommand=89, MaxBody=24*1024, HeaderSize=30;
constexpr std::uint64_t MaxRevision=9007199254740990ULL;
enum class Op : std::uint8_t {Properties=1,Catalog,ClaimApartment,ClaimGarage,ReleaseApartment,ReleaseGarage,
    Activities,Status,Profile,Start,Abort,TransferGarage};
enum class Status : std::uint16_t {Ok=200,Invalid=400,Denied=403,Missing=404,Conflict=409,RateLimited=429,Unavailable=503};
enum class Kind : std::uint8_t {Taxi=1,Cargo,Race,CheckpointSprint};
struct Key {
    std::array<std::uint8_t,16> epoch{};
    std::uint64_t generation{};
    bool valid() const noexcept {
        if(!generation)return false;
        for(auto b:epoch)if(b)return true;
        return false;
    }
    bool operator==(const Key&) const=default;
};
struct Id {
    std::array<char,48> bytes{};std::uint8_t count{};
    std::string_view text()const noexcept{return count<=bytes.size()?std::string_view(bytes.data(),count):std::string_view{};}
    bool operator==(const Id& other)const noexcept{return text()==other.text();}
};
inline bool valid_id(std::string_view s,bool property=false,bool ownership=false) noexcept {
    if(s.empty()||s.size()>48||(ownership&&s.size()!=32))return false;
    auto digit=[](char c){return c>='0'&&c<='9';};
    auto lower=[](char c){return c>='a'&&c<='z';};
    if(property&&!digit(s.front())&&!lower(s.front()))return false;
    for(char c:s){
        if(ownership){if(!digit(c)&&!(c>='a'&&c<='f'))return false;}
        else if(!digit(c)&&!lower(c)&&c!='-'&&c!='_'&&
            (property||!(c>='A'&&c<='Z')))return false;
    }
    return true;
}
inline bool set_id(std::string_view s,Id& out) noexcept {
    if(!valid_id(s))return false;
    out={};out.count=static_cast<std::uint8_t>(s.size());
    for(std::size_t i=0;i<s.size();++i)out.bytes[i]=s[i];
    return true;
}
inline std::uint64_t be64(const std::uint8_t* p) noexcept {
    std::uint64_t v=0;for(unsigned i=0;i<8;++i)v=(v<<8)|p[i];return v;
}
inline std::uint16_t be16(const std::uint8_t* p) noexcept{return std::uint16_t((unsigned(p[0])<<8)|p[1]);}
inline Key decode_key(const std::uint8_t* p) noexcept {
    Key k{};for(unsigned i=0;i<16;++i)k.epoch[i]=p[i];k.generation=be64(p+16);return k;
}
inline bool property_mutation(Op op) noexcept{return (op>=Op::ClaimApartment&&op<=Op::ReleaseGarage)||op==Op::TransferGarage;}
inline bool activity_mutation(Op op) noexcept{return op==Op::Start||op==Op::Abort;}
// Transfer uses id=target catalog ID and ownership=exact old garage token.
struct Command {Op op=Op::Properties;std::uint64_t revision{};Id id{},ownership{};};
struct WireCommand {std::array<std::uint8_t,MaxCommand+3> bytes{};std::size_t size{};};
inline bool encode(const Command& c,WireCommand& out) noexcept {
    WireCommand w{};w.bytes[0]='D';w.bytes[3]=static_cast<std::uint8_t>(c.op);std::size_t n=1;
    if(property_mutation(c.op)){
        const bool transfer=c.op==Op::TransferGarage;
        if(c.revision>MaxRevision||!valid_id(c.id.text(),transfer||c.op<=Op::ClaimGarage,!transfer&&c.op>=Op::ReleaseApartment)||
            (transfer?!valid_id(c.ownership.text(),false,true):c.ownership.count!=0))return false;
        for(unsigned i=0;i<8;++i)w.bytes[4+i]=static_cast<std::uint8_t>(c.revision>>(56-8*i));
        n+=8;
        if(transfer)for(char ch:c.ownership.text())w.bytes[3+n++]=static_cast<std::uint8_t>(ch);
        for(char ch:c.id.text())w.bytes[3+n++]=static_cast<std::uint8_t>(ch);
    }else if(c.op==Op::Start){
        if(c.revision||c.ownership.count||!valid_id(c.id.text()))return false;
        for(char ch:c.id.text())w.bytes[3+n++]=static_cast<std::uint8_t>(ch);
    }else{
        if(c.revision||c.id.count||c.ownership.count)return false;
        switch(c.op){
            case Op::Properties:case Op::Catalog:case Op::Activities:case Op::Status:case Op::Profile:case Op::Abort:break;
            default:return false;
        }
    }
    if(n>MaxCommand)return false;
    w.bytes[1]=static_cast<std::uint8_t>(n>>8);w.bytes[2]=static_cast<std::uint8_t>(n);w.size=3+n;out=w;return true;
}

struct Owned {bool present{};Id catalog{},ownership{};std::uint8_t capacity{};
    bool operator==(const Owned&)const=default;};
struct Properties {std::uint64_t revision{};Owned apartment{},garage{};std::uint8_t virtual_vehicle_count{};};
struct CatalogItem {Id id{};bool available{};std::uint8_t capacity{};};
struct CatalogGroup {std::array<CatalogItem,128> items{};std::uint16_t count{};};
struct Catalog {CatalogGroup apartments{},garages{},models{};};
struct Route {Id id{};Kind kind=Kind::Taxi;std::uint32_t limit_ms{},display_points{};std::uint8_t checkpoints{};};
struct Routes {std::array<Route,128> values{};std::uint16_t count{};};
struct Activity {std::uint8_t state{},end{};Id route{};Kind kind=Kind::Taxi;std::uint8_t next{},checkpoints{};
    std::uint32_t time_ms{},display_points{};};
struct Profile {std::uint32_t points{};std::uint16_t completions{},best_count{};};
struct Reply {
    Key key{};Op op=Op::Properties;Status status=Status::Unavailable;
    Properties properties{};Catalog catalog{};Routes routes{};Activity activity{};Profile profile{};
};
inline bool status_valid(std::uint16_t v) noexcept {switch(v){case 200:case 400:case 403:case 404:case 409:case 429:case 503:return true;default:return false;}}
inline bool header(std::span<const std::uint8_t> h,Key expected,Op op,std::size_t& length,Status& status) noexcept {
    if(h.size()!=HeaderSize||h[0]!='d'||h[1]!=static_cast<std::uint8_t>(op)||!expected.valid()||
        decode_key(h.data()+6)!=expected||!status_valid(be16(h.data()+2)))return false;
    length=be16(h.data()+4);status=static_cast<Status>(be16(h.data()+2));
    return length<=MaxBody&&(status==Status::Ok?length!=0:length==0);
}
class Reader {
    std::span<const std::uint8_t> b_;std::size_t i_{};bool valid_=true;
public:
    explicit Reader(std::span<const std::uint8_t> b) noexcept:b_(b){}
    std::uint8_t u8() noexcept {if(i_==b_.size()){valid_=false;return 0;}return b_[i_++];}
    std::uint16_t u16() noexcept{auto a=u8();return std::uint16_t((unsigned(a)<<8)|u8());}
    std::uint32_t u32() noexcept{std::uint32_t v=0;for(unsigned i=0;i<4;++i)v=(v<<8)|u8();return v;}
    std::uint64_t u64() noexcept{std::uint64_t v=0;for(unsigned i=0;i<8;++i)v=(v<<8)|u8();return v;}
    bool read_id(Id& id,bool property=false,bool ownership=false) noexcept{
        const auto n=u8();if(!valid_||n==0||n>48||b_.size()-i_<n)return false;
        auto s=std::string_view(reinterpret_cast<const char*>(b_.data()+i_),n);i_+=n;
        return valid_id(s,property,ownership)&&set_id(s,id);
    }
    bool kind(Kind& out) noexcept {auto k=u8();if(k<1||k>4)return false;out=static_cast<Kind>(k);return true;}
    bool done()const noexcept{return valid_&&i_==b_.size();}
};
inline bool read_properties(Reader& r,Properties& p) noexcept {
    p.revision=r.u64();if(p.revision>MaxRevision)return false;
    auto owned=[&](Owned& x,bool garage){auto v=r.u8();if(v>1)return false;x.present=v==1;
        if(!x.present)return true;
        if(!r.read_id(x.catalog,true)||!r.read_id(x.ownership,false,true))return false;
        if(garage){x.capacity=r.u8();if(x.capacity>16)return false;}return true;};
    if(!owned(p.apartment,false)||!owned(p.garage,true))return false;
    p.virtual_vehicle_count=r.u8();return p.virtual_vehicle_count<=16;
}
inline bool read_catalog(Reader& r,Catalog& c) noexcept{
    auto group=[&](CatalogGroup& g,bool garage,bool availability){
        g.count=r.u16();if(g.count>g.items.size())return false;
        for(unsigned i=0;i<g.count;++i){
            auto& x=g.items[i];if(!r.read_id(x.id,true))return false;
            for(unsigned j=0;j<i;++j)if(g.items[j].id==x.id)return false;
            if(availability){auto a=r.u8();if(a>1)return false;x.available=a==1;}
            if(garage){x.capacity=r.u8();if(!x.capacity||x.capacity>16)return false;}
        }
        return true;
    };
    return group(c.apartments,false,true)&&group(c.garages,true,true)&&group(c.models,false,false);
}
inline bool read_routes(Reader& r,Routes& a) noexcept{
    a.count=r.u16();if(a.count>a.values.size())return false;
    for(unsigned i=0;i<a.count;++i){
        auto& x=a.values[i];if(!r.read_id(x.id)||!r.kind(x.kind))return false;
        for(unsigned j=0;j<i;++j)if(a.values[j].id==x.id)return false;
        x.limit_ms=r.u32();x.display_points=r.u32();x.checkpoints=r.u8();
        if(x.limit_ms<30000||x.limit_ms>1800000||!x.display_points||x.display_points>100000||x.checkpoints<2||x.checkpoints>16)return false;
    }
    return true;
}
inline bool read_activity(Reader& r,Activity& a) noexcept{
    a.state=r.u8();if(a.state==0)return true;
    if(a.state==1){
        if(!r.read_id(a.route)||!r.kind(a.kind))return false;
        a.next=r.u8();a.checkpoints=r.u8();a.time_ms=r.u32();
        return a.checkpoints>=2&&a.checkpoints<=16&&a.next<=a.checkpoints&&a.time_ms<=1800000;
    }
    if(a.state!=2)return false;
    a.end=r.u8();if(a.end<1||a.end>10)return false;
    if(a.end!=10)return true;
    if(!r.read_id(a.route)||!r.kind(a.kind))return false;
    a.display_points=r.u32();a.time_ms=r.u32();
    return a.display_points>0&&a.display_points<=100000&&a.time_ms<=1800000;
}
inline bool decode(std::span<const std::uint8_t> frame,Key expected,const Command& command,Reply& output) noexcept {
    WireCommand request{};if(frame.size()<HeaderSize||!encode(command,request))return false;
    Reply x{};x.op=command.op;x.key=expected;std::size_t n=0;
    if(!header(frame.first(HeaderSize),expected,command.op,n,x.status)||frame.size()!=HeaderSize+n)return false;
    if(x.status!=Status::Ok){output=x;return true;}
    Reader r(frame.subspan(HeaderSize));bool ok=false;
    switch(command.op){
    case Op::Properties:case Op::ClaimApartment:case Op::ClaimGarage:case Op::ReleaseApartment:case Op::ReleaseGarage:case Op::TransferGarage:
        ok=read_properties(r,x.properties);
        if(ok&&property_mutation(command.op)){
            ok=command.revision<MaxRevision&&x.properties.revision==command.revision+1;
            if(command.op==Op::ClaimApartment)ok=ok&&x.properties.apartment.present&&x.properties.apartment.catalog==command.id;
            if(command.op==Op::ClaimGarage)ok=ok&&x.properties.garage.present&&x.properties.garage.catalog==command.id;
            if(command.op==Op::ReleaseApartment)ok=ok&&!x.properties.apartment.present;
            if(command.op==Op::ReleaseGarage)ok=ok&&!x.properties.garage.present;
            if(command.op==Op::TransferGarage)ok=ok&&x.properties.garage.present&&x.properties.garage.catalog==command.id&&
                x.properties.garage.ownership!=command.ownership&&x.properties.garage.capacity>0&&
                x.properties.garage.capacity>=x.properties.virtual_vehicle_count;
        }
        break;
    case Op::Catalog:ok=read_catalog(r,x.catalog);break;
    case Op::Activities:ok=read_routes(r,x.routes);break;
    case Op::Status:case Op::Start:case Op::Abort:
        ok=read_activity(r,x.activity);
        if(command.op==Op::Start)ok=ok&&x.activity.state==1&&x.activity.route==command.id;
        if(command.op==Op::Abort)ok=ok&&x.activity.state!=1;
        break;
    case Op::Profile:
        x.profile.points=r.u32();x.profile.completions=r.u16();x.profile.best_count=r.u16();
        ok=x.profile.points<=204800000&&x.profile.completions<=2048&&x.profile.best_count<=x.profile.completions;
        break;
    default:return false;
    }
    if(!ok||!r.done())return false;
    output=x;return true;
}

// Pure, non-effecting menu state. One admission per instance, one explicit
// outstanding command, never retries and clears all views on uncertainty.
// Existing production FrameBridge does not instantiate or invoke this.
class MenuState {
    Key key_{};bool closed_=false,pending_=false;
    Command command_{};
    bool properties_valid_=false,catalog_valid_=false,routes_valid_=false,activity_valid_=false,profile_valid_=false;
    Properties properties_{};Catalog catalog_{};Routes routes_{};Activity activity_{};Profile profile_{};
    bool available(const CatalogGroup& g,const Id& id)const noexcept {
        for(unsigned i=0;i<g.count;++i)if(g.items[i].id==id&&g.items[i].available)return true;
        return false;
    }
    bool transfer_target(const Id& id)const noexcept{
        for(unsigned i=0;i<catalog_.garages.count;++i){
            const auto& item=catalog_.garages.items[i];
            if(item.id==id&&item.available&&item.capacity>=properties_.virtual_vehicle_count)return true;
        }
        return false;
    }
public:
    explicit MenuState(Key key) noexcept:key_(key),closed_(!key.valid()){}
    void close() noexcept {
        closed_=true;pending_=false;key_={};properties_valid_=catalog_valid_=routes_valid_=activity_valid_=profile_valid_=false;
        properties_={};catalog_={};routes_={};activity_={};profile_={};
    }
    bool can_use()const noexcept{return !closed_&&key_.valid();}
    bool matches(Key key)const noexcept{return can_use()&&key_==key;}
    const Properties* properties()const noexcept{return properties_valid_?&properties_:nullptr;}
    const Catalog* catalog()const noexcept{return catalog_valid_?&catalog_:nullptr;}
    const Routes* routes()const noexcept{return routes_valid_?&routes_:nullptr;}
    const Activity* activity()const noexcept{return activity_valid_?&activity_:nullptr;}
    const Profile* profile()const noexcept{return profile_valid_?&profile_:nullptr;}
    bool begin(const Command& c) noexcept {
        WireCommand check{};if(!can_use()||pending_||!encode(c,check))return false;
        if(property_mutation(c.op)){
            if(!properties_valid_||properties_.revision!=c.revision)return false;
            switch(c.op){
            case Op::ClaimApartment:if(properties_.apartment.present||!catalog_valid_||!available(catalog_.apartments,c.id))return false;break;
            case Op::ClaimGarage:if(properties_.garage.present||!catalog_valid_||!available(catalog_.garages,c.id))return false;break;
            case Op::ReleaseApartment:if(!properties_.apartment.present||properties_.apartment.ownership!=c.id)return false;break;
            case Op::ReleaseGarage:if(!properties_.garage.present||properties_.garage.ownership!=c.id||properties_.virtual_vehicle_count!=0)return false;break;
            case Op::TransferGarage:
                if(!properties_.garage.present||properties_.garage.ownership!=c.ownership||
                    properties_.garage.catalog==c.id||!catalog_valid_||!transfer_target(c.id))return false;
                break;
            default:return false;
            }
            properties_valid_=false;catalog_valid_=false;
        }
        if(activity_mutation(c.op)){
            if(!activity_valid_)return false;
            if(c.op==Op::Start){
                if(activity_.state==1||!routes_valid_)return false;
                bool found=false;for(unsigned i=0;i<routes_.count;++i)if(routes_.values[i].id==c.id)found=true;
                if(!found)return false;
            }else if(activity_.state!=1)return false;
            activity_valid_=false;profile_valid_=false;
        }
        if(c.op==Op::Properties)properties_valid_=false;
        if(c.op==Op::Catalog)catalog_valid_=false;
        if(c.op==Op::Activities)routes_valid_=false;
        if(c.op==Op::Status)activity_valid_=false;
        if(c.op==Op::Profile)profile_valid_=false;
        command_=c;pending_=true;return true;
    }
    bool accept(std::span<const std::uint8_t> frame,Status& status) noexcept {
        Reply r{};if(!pending_||!can_use()||!decode(frame,key_,command_,r)){close();return false;}
        pending_=false;status=r.status;
        if(status!=Status::Ok)return true;
        if(r.op==Op::TransferGarage && (properties_.virtual_vehicle_count!=r.properties.virtual_vehicle_count||
            properties_.apartment!=r.properties.apartment)){close();return false;}
        switch(r.op){
        case Op::Properties:case Op::ClaimApartment:case Op::ClaimGarage:case Op::ReleaseApartment:case Op::ReleaseGarage:case Op::TransferGarage:
            properties_=r.properties;properties_valid_=true;break;
        case Op::Catalog:catalog_=r.catalog;catalog_valid_=true;break;
        case Op::Activities:routes_=r.routes;routes_valid_=true;break;
        case Op::Status:case Op::Start:case Op::Abort:activity_=r.activity;activity_valid_=true;break;
        case Op::Profile:profile_=r.profile;profile_valid_=true;break;
        default:close();return false;
        }
        return true;
    }
};
} // namespace llct1::domain
