// Standalone test-only typed D/d contract. No UI, native IPC, actual entitlement or game effect.
import Foundation

enum DomainFailure: Error, Equatable {case invalidRequest, refreshRequired, malformed, uncertainMutation}
enum DomainStatus: UInt16 {case ok=200,invalid=400,denied=403,missing=404,conflict=409,rateLimited=429,unavailable=503}
enum DomainCommand {
    case readProperties, catalog, claimApartment(UInt64,String),claimGarage(UInt64,String),releaseApartment(UInt64,String),releaseGarage(UInt64,String),listActivities,activityStatus,activityProfile,startActivity(String),abortActivity
    var opcode:UInt8 {switch self{case .readProperties:return 1;case .catalog:return 2;case .claimApartment:return 3;case .claimGarage:return 4;case .releaseApartment:return 5;case .releaseGarage:return 6;case .listActivities:return 7;case .activityStatus:return 8;case .activityProfile:return 9;case .startActivity:return 10;case .abortActivity:return 11}}
    var propertyMutation:(UInt64,String)? {switch self{case let .claimApartment(r,id),let .claimGarage(r,id),let .releaseApartment(r,id),let .releaseGarage(r,id):return(r,id);default:return nil}}
    var activityMutation:Bool {opcode==10||opcode==11}
    var mutates:Bool{propertyMutation != nil||activityMutation}
    func request()throws->Data{
        var b=Data([opcode])
        if let (revision,id)=propertyMutation {
            guard revision<=DomainCodec.maxRevision,(opcode<=4 ? DomainCodec.catalogID(id):DomainCodec.ownershipID(id)) else{throw DomainFailure.invalidRequest}
            for i in stride(from:56,through:0,by:-8){b.append(UInt8(truncatingIfNeeded:revision>>i))};b.append(contentsOf:id.utf8)
        }else if case let .startActivity(id)=self {guard DomainCodec.routeID(id) else{throw DomainFailure.invalidRequest};b.append(contentsOf:id.utf8)}
        guard (1...57).contains(b.count) else{throw DomainFailure.invalidRequest};return b
    }
}
struct DomainDescriptor: Equatable {let id,label:String;let available:Bool?;let capacity:Int?}
struct DomainOwnership: Equatable {let id,label,ownershipID:String;let available:Bool?;let capacity:Int?}
struct DomainVehicle: Equatable {let vehicleID:String;let model:DomainDescriptor}
struct DomainProperties: Equatable {let revision:UInt64;let apartment,garage:DomainOwnership?;let vehicles:[DomainVehicle]}
struct DomainCatalog: Equatable {let apartments,garages,vehicleModels:[DomainDescriptor]}
enum DomainKind:String {case taxi="Taxi",cargo="Cargo",race="Race",checkpointSprint="CheckpointSprint"}
struct DomainPoint:Equatable {let x,y,z:Double}
struct DomainRoute:Equatable {let id:String;let kind:DomainKind;let radiusM,timeLimitMs,points:Int;let checkpoints:[DomainPoint]}
struct DomainActive:Equatable {let runID,routeID:String;let kind:DomainKind;let nextCheckpoint,checkpoints,remainingMs:Int}
struct DomainReceipt:Equatable {let runID,routeID:String;let kind:DomainKind;let points,elapsedMs:Int}
enum DomainEnd:String {case sampleGap="sample-gap",expired,notCredited="not-credited",unsafeOrStale="unsafe-or-stale",vehicleOrRoleChanged="vehicle-or-role-changed",movementDiscontinuity="movement-discontinuity",aborted,adapterInvalidated="adapter-invalidated",disconnected,completed}
struct DomainActivityStatus:Equatable {let active:DomainActive?;let end:DomainEnd?;let receipt:DomainReceipt?}
struct DomainBest:Equatable {let routeID:String;let bestMs,completions:Int}
struct DomainActivityProfile:Equatable {let points,completions:Int;let best:[DomainBest]}
enum DomainValue:Equatable {case properties(DomainProperties),catalog(DomainCatalog),routes([DomainRoute]),activityStatus(DomainActivityStatus),activityProfile(DomainActivityProfile)}
struct DomainResult:Equatable {let status:DomainStatus;let value:DomainValue?}

// A bounded strict JSON reader rejects duplicate *decoded* keys, unknown types,
// invalid UTF-8/escapes, depth, trailing bytes, and exact JSON number grammar.
// Foundation's object parser alone silently collapses duplicate dictionary keys.
private indirect enum J {case object([String:J]),array([J]),text(String),number(String),bool(Bool),null}
private struct StrictDomainJSON {
    let b:[UInt8];var i=0,nodes=0
    init(_ data:Data)throws{guard data.count<=262144,String(data:data,encoding:.utf8) != nil else{throw DomainFailure.malformed};b=[UInt8](data)}
    mutating func ws(){while i<b.count && [9,10,13,32].contains(b[i]){i+=1}}
    mutating func take(_ v:UInt8)->Bool{ws();if i<b.count&&b[i]==v{i+=1;return true};return false}
    mutating func string()throws->String {
        ws();let start=i;guard i<b.count,b[i]==34 else{throw DomainFailure.malformed};i+=1
        while i<b.count {let x=b[i];i+=1
            if x==34 {guard let s=try? JSONDecoder().decode(String.self,from:Data(b[start..<i])) else{throw DomainFailure.malformed};return s}
            if x<32{throw DomainFailure.malformed};if x==92 {guard i<b.count else{throw DomainFailure.malformed};i+=1}
        };throw DomainFailure.malformed
    }
    mutating func literal(_ text:String,_ value:J)throws->J {let x=Array(text.utf8);guard i+x.count<=b.count,Array(b[i..<i+x.count])==x else{throw DomainFailure.malformed};i+=x.count;return value}
    mutating func value(_ depth:Int=0)throws->J{
        ws();nodes+=1;guard depth<=12,nodes<=18000,i<b.count else{throw DomainFailure.malformed}
        switch b[i] {
        case 123:
            i+=1;var o=[String:J]();if take(125){return .object(o)}
            repeat{let k=try string();guard o[k]==nil,o.count<32,take(58) else{throw DomainFailure.malformed};o[k]=try value(depth+1)}while take(44)
            guard take(125) else{throw DomainFailure.malformed};return .object(o)
        case 91:
            i+=1;var a=[J]();if take(93){return .array(a)}
            repeat{guard a.count<2048 else{throw DomainFailure.malformed};a.append(try value(depth+1))}while take(44)
            guard take(93) else{throw DomainFailure.malformed};return .array(a)
        case 34:return .text(try string())
        case 116:return try literal("true",.bool(true))
        case 102:return try literal("false",.bool(false))
        case 110:return try literal("null",.null)
        default:
            let start=i;while i<b.count,([45,43,46,69,101].contains(b[i])||(48...57).contains(b[i])){i+=1}
            guard i>start,i-start<=64,let s=String(bytes:b[start..<i],encoding:.ascii),s.range(of:"^-?(0|[1-9][0-9]*)(\\.[0-9]+)?([eE][+-]?[0-9]+)?$",options:.regularExpression) != nil else{throw DomainFailure.malformed}
            return .number(s)
        }
    }
    mutating func parse()throws->J{let v=try value();ws();guard i==b.count else{throw DomainFailure.malformed};return v}
}
extension J {
    fileprivate func fields(_ required:[String],_ optional:[String]=[])throws->[String:J]{guard case let .object(o)=self,Set(required).isSubset(of:Set(o.keys)),Set(o.keys).isSubset(of:Set(required+optional)) else{throw DomainFailure.malformed};return o}
    fileprivate func text(_ valid:(String)->Bool)throws->String{guard case let .text(s)=self,valid(s) else{throw DomainFailure.malformed};return s}
    fileprivate func int(_ lo:Int,_ hi:Int)throws->Int{guard case let .number(s)=self,let n=Int(s),n>=lo,n<=hi else{throw DomainFailure.malformed};return n}
    fileprivate func uint(_ hi:UInt64)throws->UInt64{guard case let .number(s)=self,let n=UInt64(s),n<=hi else{throw DomainFailure.malformed};return n}
    fileprivate func coordinate()throws->Double{guard case let .number(s)=self,let n=Double(s),n.isFinite,abs(n)<=100000 else{throw DomainFailure.malformed};return n}
    fileprivate func boolean()throws->Bool{guard case let .bool(v)=self else{throw DomainFailure.malformed};return v}
    fileprivate var null:Bool{if case .null=self{return true};return false}
    fileprivate func array<T>(_ lo:Int,_ hi:Int,_ parse:(J)throws->T)throws->[T]{guard case let .array(a)=self,(lo...hi).contains(a.count) else{throw DomainFailure.malformed};return try a.map(parse)}
}

enum DomainCodec {
    static let maxRevision:UInt64=9007199254740990
    static let maxResponse=262144
    static func catalogID(_ s:String)->Bool{let a=Array(s.utf8);return (1...48).contains(a.count)&&((97...122).contains(a[0])||(48...57).contains(a[0]))&&a.allSatisfy{(97...122).contains($0)||(48...57).contains($0)||$0==45||$0==95}}
    static func ownershipID(_ s:String)->Bool{s.utf8.count==32&&s.utf8.allSatisfy{(48...57).contains($0)||(97...102).contains($0)}}
    static func routeID(_ s:String)->Bool{(1...48).contains(s.utf8.count)&&s.utf8.allSatisfy{(65...90).contains($0)||(97...122).contains($0)||(48...57).contains($0)||$0==45||$0==95}}
    private static func label(_ j:J)throws->String{try j.text{(1...256).contains($0.utf8.count)}}
    private static func kind(_ j:J)throws->DomainKind{guard let k=DomainKind(rawValue:try j.text({_ in true})) else{throw DomainFailure.malformed};return k}
    private static func descriptor(_ j:J,_ garage:Bool,_ available:Bool)throws->DomainDescriptor{
        let o=try j.fields(["id","label"]+(garage ? ["capacity"]:[])+(available ? ["available"]:[]));return try DomainDescriptor(id:o["id"]!.text(catalogID),label:label(o["label"]!),available:o["available"]?.boolean(),capacity:o["capacity"]?.int(1,16))
    }
    private static func ownership(_ j:J,_ garage:Bool)throws->DomainOwnership?{
        if j.null{return nil};let o=try j.fields(["id","label","ownershipId"],garage ? ["available","capacity"]:["available"])
        return try DomainOwnership(id:o["id"]!.text(catalogID),label:label(o["label"]!),ownershipID:o["ownershipId"]!.text(ownershipID),available:o["available"]?.boolean(),capacity:o["capacity"]?.int(1,16))
    }
    private static func properties(_ j:J)throws->DomainProperties{
        let o=try j.fields(["revision","apartment","garage","vehicles","nativeEffects"]);guard try !o["nativeEffects"]!.boolean() else{throw DomainFailure.malformed}
        let cars=try o["vehicles"]!.array(0,16){v in let x=try v.fields(["vehicleId","model","status"]);_=try x["status"]!.text{$0=="virtual-entitlement"};return try DomainVehicle(vehicleID:x["vehicleId"]!.text(ownershipID),model:descriptor(x["model"]!,false,false))}
        guard Set(cars.map(\.vehicleID)).count==cars.count else{throw DomainFailure.malformed}
        return try DomainProperties(revision:o["revision"]!.uint(maxRevision),apartment:ownership(o["apartment"]!,false),garage:ownership(o["garage"]!,true),vehicles:cars)
    }
    private static func catalog(_ j:J)throws->DomainCatalog{let o=try j.fields(["apartments","garages","vehicleModels"]);return try DomainCatalog(apartments:o["apartments"]!.array(0,128){try descriptor($0,false,true)},garages:o["garages"]!.array(0,128){try descriptor($0,true,true)},vehicleModels:o["vehicleModels"]!.array(0,128){try descriptor($0,false,false)})}
    private static func route(_ j:J)throws->DomainRoute{let o=try j.fields(["id","kind","radiusM","timeLimitMs","points","checkpoints"]);return try DomainRoute(id:o["id"]!.text(routeID),kind:kind(o["kind"]!),radiusM:o["radiusM"]!.int(4,30),timeLimitMs:o["timeLimitMs"]!.int(30000,1800000),points:o["points"]!.int(1,100000),checkpoints:o["checkpoints"]!.array(2,16){v in let a=try v.array(3,3){try $0.coordinate()};return DomainPoint(x:a[0],y:a[1],z:a[2])})}
    private static func activity(_ j:J)throws->DomainActivityStatus{
        let o=try j.fields(["active","lastResult"]),a=o["active"]!,r=o["lastResult"]!
        if !a.null {guard r.null else{throw DomainFailure.malformed};let x=try a.fields(["runId","routeId","kind","nextCheckpoint","checkpoints","remainingMs"]);let n=try x["checkpoints"]!.int(2,16);return try DomainActivityStatus(active:DomainActive(runID:x["runId"]!.text(ownershipID),routeID:x["routeId"]!.text(routeID),kind:kind(x["kind"]!),nextCheckpoint:x["nextCheckpoint"]!.int(0,n),checkpoints:n,remainingMs:x["remainingMs"]!.int(0,1800000)),end:nil,receipt:nil)}
        if r.null{return DomainActivityStatus(active:nil,end:nil,receipt:nil)}
        guard case let .object(raw)=r,let status=raw["status"],let end=DomainEnd(rawValue:try status.text({_ in true})) else{throw DomainFailure.malformed}
        if end != .completed {_=try r.fields(["status"]);return DomainActivityStatus(active:nil,end:end,receipt:nil)}
        let x=try r.fields(["status","routeId","kind","points","elapsedMs","runId"]);return try DomainActivityStatus(active:nil,end:end,receipt:DomainReceipt(runID:x["runId"]!.text(ownershipID),routeID:x["routeId"]!.text(routeID),kind:kind(x["kind"]!),points:x["points"]!.int(1,100000),elapsedMs:x["elapsedMs"]!.int(0,1800000)))
    }
    private static func profile(_ j:J)throws->DomainActivityProfile{let o=try j.fields(["points","completions","best"]);return try DomainActivityProfile(points:o["points"]!.int(0,204800000),completions:o["completions"]!.int(0,2048),best:o["best"]!.array(0,2048){v in let x=try v.fields(["routeId","bestMs","completions"]);return try DomainBest(routeID:x["routeId"]!.text(routeID),bestMs:x["bestMs"]!.int(0,1800000),completions:x["completions"]!.int(1,2048))})}
    static func parse(_ data:Data,command:DomainCommand)throws->DomainValue{
        var parser=try StrictDomainJSON(data);let j=try parser.parse();let v:DomainValue
        switch command {
        case .readProperties,.claimApartment,.claimGarage,.releaseApartment,.releaseGarage:
            let p=try properties(j)
            if let (prior,id)=command.propertyMutation{guard p.revision==prior+1 else{throw DomainFailure.malformed};switch command{case .claimApartment:guard p.apartment?.id==id else{throw DomainFailure.malformed};case .claimGarage:guard p.garage?.id==id else{throw DomainFailure.malformed};case .releaseApartment:guard p.apartment==nil else{throw DomainFailure.malformed};case .releaseGarage:guard p.garage==nil else{throw DomainFailure.malformed};default:break}}
            v = .properties(p)
        case .catalog:v = .catalog(try catalog(j))
        case .listActivities:v = .routes(try j.array(0,128,route))
        case .activityStatus,.startActivity,.abortActivity:
            let a=try activity(j);if case let .startActivity(id)=command{guard a.active?.routeID==id else{throw DomainFailure.malformed}};if case .abortActivity=command{guard a.active==nil else{throw DomainFailure.malformed}};v = .activityStatus(a)
        case .activityProfile:v = .activityProfile(try profile(j))
        };return v
    }
}
