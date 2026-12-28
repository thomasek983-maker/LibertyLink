// SPDX-License-Identifier: GPL-3.0-only
// Portable strict codecs for the isolated Mac Community launcher fixture.
// Nothing in this file opens a network connection, touches a game or contains credentials.
import Foundation

enum LLFixtureFailure: Error { case invalid, unavailable, concurrent, stale, refused, uncertain }

struct LLFixtureReader {
    private let bytes: [UInt8]
    private var index = 0
    init(_ bytes: [UInt8]) { self.bytes = bytes }
    var done: Bool { index == bytes.count }
    mutating func read(_ count: Int) throws -> [UInt8] {
        guard count >= 0, count <= bytes.count - index else { throw LLFixtureFailure.invalid }
        defer { index += count }
        return Array(bytes[index..<index+count])
    }
    mutating func number(_ width: Int) throws -> UInt64 {
        guard (1...8).contains(width) else { throw LLFixtureFailure.invalid }
        return try read(width).reduce(UInt64(0)) { ($0 << 8) | UInt64($1) }
    }
    mutating func u8() throws -> UInt8 { UInt8(try number(1)) }
    mutating func u16() throws -> UInt16 { UInt16(try number(2)) }
    mutating func u32() throws -> UInt32 { UInt32(try number(4)) }
    mutating func u64() throws -> UInt64 { try number(8) }
}
func llFixtureBE(_ value: UInt64, _ width: Int) -> [UInt8] {
    precondition((1...8).contains(width))
    return (0..<width).reversed().map { UInt8(truncatingIfNeeded: value >> ($0 * 8)) }
}
func llFixtureASCII(_ bytes: [UInt8]) throws -> String {
    guard bytes.allSatisfy({ $0 < 128 }), let value = String(bytes: bytes, encoding: .ascii) else {
        throw LLFixtureFailure.invalid
    }
    return value
}
enum LLFixtureIDKind { case catalog, ownership, route }
func llFixtureID(_ text: String, _ kind: LLFixtureIDKind) -> Bool {
    let b = Array(text.utf8)
    let lower: (UInt8) -> Bool = { (97...122).contains($0) }
    let digit: (UInt8) -> Bool = { (48...57).contains($0) }
    switch kind {
    case .ownership: return b.count == 32 && b.allSatisfy { digit($0) || (97...102).contains($0) }
    case .catalog:
        guard (1...48).contains(b.count), let first = b.first, lower(first) || digit(first) else { return false }
        return b.allSatisfy { lower($0) || digit($0) || $0 == 45 || $0 == 95 }
    case .route:
        return (1...48).contains(b.count) && b.allSatisfy { lower($0) || digit($0) || (65...90).contains($0) || $0 == 45 || $0 == 95 }
    }
}
func llFixtureOpaque(_ text: String) -> Bool {
    let b = Array(text.utf8)
    guard b.count == 43, b.allSatisfy({ (65...90).contains($0) || (97...122).contains($0) || (48...57).contains($0) || $0 == 45 || $0 == 95 }),
          let data = Data(base64Encoded: text.replacingOccurrences(of: "-", with: "+").replacingOccurrences(of: "_", with: "/") + "="),
          data.count == 32 else { return false }
    return data.base64EncodedString().replacingOccurrences(of: "+", with: "-").replacingOccurrences(of: "/", with: "_").replacingOccurrences(of: "=", with: "") == text
}

struct LLFixturePeer: Equatable, Hashable {
    let epoch: [UInt8]
    let generation: UInt64
    init(epoch: [UInt8], generation: UInt64) throws {
        guard epoch.count == 16, epoch.contains(where: { $0 != 0 }), generation != 0 else { throw LLFixtureFailure.invalid }
        self.epoch = epoch; self.generation = generation
    }
    var wire: [UInt8] { epoch + llFixtureBE(generation, 8) }
    static func read(_ reader: inout LLFixtureReader) throws -> LLFixturePeer {
        let epoch = try reader.read(16)
        let generation = try reader.u64()
        return try LLFixturePeer(epoch: epoch, generation: generation)
    }
}
// The dedicated relay provides semantic time/weather, never an engine enum.
struct LLFixtureScene: Equatable {
    let tick: UInt64
    let minute: UInt16
    let weather: UInt8
    static func parse(_ bytes: [UInt8], peer: LLFixturePeer, previous: LLFixtureScene?) throws -> LLFixtureScene {
        var r = LLFixtureReader(bytes)
        guard bytes.count == 36, try r.u8() == 119, try LLFixturePeer.read(&r) == peer else { throw LLFixtureFailure.invalid }
        let tick = try r.u64(), minute = try r.u16(), weather = try r.u8()
        guard r.done, tick <= 9_223_372_036, minute == UInt16((480 + (tick / 2) % 1440) % 1440),
              weather == UInt8((tick / 360) % 3) else { throw LLFixtureFailure.invalid }
        let next = LLFixtureScene(tick:tick,minute:minute,weather:weather)
        if let old = previous, tick < old.tick || (tick == old.tick && next != old) { throw LLFixtureFailure.stale }
        return next
    }
    func wire(_ peer: LLFixturePeer) -> [UInt8] {
        [119] + peer.wire + llFixtureBE(tick,8) + llFixtureBE(UInt64(minute),2) + [weather]
    }
}
struct LLFixturePose: Equatable {
    let x: Float, y: Float, z: Float
    init(x: Float, y: Float, z: Float) throws {
        guard [x,y,z].allSatisfy({ $0.isFinite && abs($0) <= 100_000 }) else { throw LLFixtureFailure.invalid }
        self.x = x; self.y = y; self.z = z
    }
    var wire: [UInt8] { llFixtureBE(UInt64(x.bitPattern),4) + llFixtureBE(UInt64(y.bitPattern),4) + llFixtureBE(UInt64(z.bitPattern),4) }
    static func read(_ reader: inout LLFixtureReader) throws -> LLFixturePose {
        let x = try reader.u32(), y = try reader.u32(), z = try reader.u32()
        return try LLFixturePose(x: Float(bitPattern: x), y: Float(bitPattern: y), z: Float(bitPattern: z))
    }
}
struct LLFixtureSample: Equatable { let peer: LLFixturePeer; let sequence: UInt32; let pose: LLFixturePose }
struct LLFixtureAdmission {
    let peer: LLFixturePeer
    let binding: String // transport-private; never encoded on native channel
    static func parse(_ bytes: [UInt8], previous: LLFixtureAdmission?) throws -> LLFixtureAdmission {
        var r = LLFixtureReader(bytes)
        guard try r.u8() == 66 else { throw LLFixtureFailure.invalid } // B never A
        let peer = try LLFixturePeer.read(&r)
        let binding = try llFixtureASCII(r.read(43))
        guard r.done, llFixtureOpaque(binding) else { throw LLFixtureFailure.invalid }
        if let p = previous {
            guard p.peer.epoch == peer.epoch, peer.generation > p.peer.generation, binding != p.binding else { throw LLFixtureFailure.stale }
        }
        return LLFixtureAdmission(peer: peer, binding: binding)
    }
}
func llFixtureSnapshot(_ bytes: [UInt8], selfPeer: LLFixturePeer) throws -> [LLFixtureSample] {
    var r = LLFixtureReader(bytes)
    guard try r.u8() == 84 else { throw LLFixtureFailure.invalid } // T never S
    let count = try Int(r.u8())
    guard count <= 3 else { throw LLFixtureFailure.invalid }
    var seen = Set<LLFixturePeer>(), samples = [LLFixtureSample]()
    for _ in 0..<count {
        let p = try LLFixturePeer.read(&r), sequence = try r.u32(), pose = try LLFixturePose.read(&r)
        guard p != selfPeer, p.epoch == selfPeer.epoch, sequence != 0, seen.insert(p).inserted else { throw LLFixtureFailure.invalid }
        samples.append(LLFixtureSample(peer:p, sequence:sequence, pose:pose))
    }
    guard r.done else { throw LLFixtureFailure.invalid }
    return samples
}

// JSONSerialization by itself accepts duplicate fields. A bounded tokenizer first
// builds a strict tree; individual quoted tokens are decoded only as strings.
private enum LLFixtureJSON {
    case object([String: LLFixtureJSON]), array([LLFixtureJSON]), string(String), number(String), boolean(Bool), null
    func object(_ required: [String], optional: [String] = []) throws -> [String: LLFixtureJSON] {
        guard case .object(let m) = self, Set(required).isSubset(of: Set(m.keys)),
              Set(m.keys).isSubset(of: Set(required + optional)) else { throw LLFixtureFailure.invalid }
        return m
    }
    func values(_ min: Int, _ max: Int) throws -> [LLFixtureJSON] {
        guard case .array(let a) = self, (min...max).contains(a.count) else { throw LLFixtureFailure.invalid }; return a
    }
    func text() throws -> String { guard case .string(let s) = self else { throw LLFixtureFailure.invalid }; return s }
    func id(_ kind: LLFixtureIDKind) throws -> String { let s = try text(); guard llFixtureID(s,kind) else { throw LLFixtureFailure.invalid }; return s }
    func uint(_ min: UInt64, _ max: UInt64) throws -> UInt64 {
        guard case .number(let n) = self, !n.hasPrefix("-"), let v = UInt64(n), (min...max).contains(v) else { throw LLFixtureFailure.invalid }; return v
    }
    func bool() throws -> Bool { guard case .boolean(let b) = self else { throw LLFixtureFailure.invalid }; return b }
    var isNull: Bool { if case .null = self { return true }; return false }
    func checkCoordinate() throws {
        guard case .number(let n) = self, let v = Double(n), v.isFinite, abs(v) <= 100_000 else { throw LLFixtureFailure.invalid }
    }
}
private struct LLFixtureJSONParser {
    let b: [UInt8]; var index = 0; var budget = 50_000
    init(_ data: [UInt8]) throws {
        guard !data.isEmpty, data.count <= 262_144, String(bytes: data, encoding: .utf8) != nil else { throw LLFixtureFailure.invalid }; b = data
    }
    mutating func ws() { while index < b.count && [UInt8(32),9,10,13].contains(b[index]) { index += 1 } }
    mutating func take(_ x: UInt8) -> Bool { ws(); guard index < b.count, b[index] == x else { return false }; index += 1; return true }
    mutating func expect(_ x: UInt8) throws { guard take(x) else { throw LLFixtureFailure.invalid } }
    mutating func quoted() throws -> String {
        ws(); let start = index
        guard index < b.count, b[index] == 34 else { throw LLFixtureFailure.invalid }; index += 1
        while index < b.count {
            let c = b[index]; index += 1
            if c == 34 {
                guard let string = try JSONSerialization.jsonObject(with: Data(b[start..<index]), options: [.fragmentsAllowed]) as? String else { throw LLFixtureFailure.invalid }
                return string
            }
            if c < 32 { throw LLFixtureFailure.invalid }
            if c == 92 {
                guard index < b.count else { throw LLFixtureFailure.invalid }
                let e = b[index]; index += 1
                if e == 117 {
                    guard index+4 <= b.count, b[index..<index+4].allSatisfy({ (48...57).contains($0) || (65...70).contains($0) || (97...102).contains($0) }) else { throw LLFixtureFailure.invalid }; index += 4
                } else if ![UInt8(34),92,47,98,102,110,114,116].contains(e) { throw LLFixtureFailure.invalid }
            }
        }
        throw LLFixtureFailure.invalid
    }
    mutating func literal(_ s: String) throws {
        let a = Array(s.utf8)
        guard a.count <= b.count-index, Array(b[index..<index+a.count]) == a else { throw LLFixtureFailure.invalid }; index += a.count
    }
    mutating func digits() -> Int { let start = index; while index < b.count && (48...57).contains(b[index]) { index += 1 }; return index-start }
    mutating func numeric() throws -> String {
        let start = index
        if index < b.count && b[index] == 45 { index += 1 }
        guard index < b.count else { throw LLFixtureFailure.invalid }
        if b[index] == 48 { index += 1 } else {
            guard (49...57).contains(b[index]), digits() > 0 else { throw LLFixtureFailure.invalid }
        }
        if index < b.count && b[index] == 46 { index += 1; guard digits() > 0 else { throw LLFixtureFailure.invalid } }
        if index < b.count && (b[index] == 69 || b[index] == 101) {
            index += 1; if index < b.count && (b[index] == 43 || b[index] == 45) { index += 1 }
            guard digits() > 0 else { throw LLFixtureFailure.invalid }
        }
        guard index-start <= 64 else { throw LLFixtureFailure.invalid }; return String(decoding:b[start..<index],as:UTF8.self)
    }
    mutating func value(_ depth: Int = 0) throws -> LLFixtureJSON {
        ws(); budget -= 1
        guard depth <= 12, budget >= 0, index < b.count else { throw LLFixtureFailure.invalid }
        switch b[index] {
        case 123:
            index += 1; var m = [String: LLFixtureJSON]()
            if take(125) { return .object(m) }
            repeat {
                let k = try quoted(); guard m[k] == nil else { throw LLFixtureFailure.invalid }; try expect(58)
                m[k] = try value(depth+1)
                if take(125) { return .object(m) }; try expect(44)
            } while true
        case 91:
            index += 1; var a = [LLFixtureJSON]()
            if take(93) { return .array(a) }
            repeat { a.append(try value(depth+1)); if take(93) { return .array(a) }; try expect(44) } while true
        case 34: return .string(try quoted())
        case 116: try literal("true"); return .boolean(true)
        case 102: try literal("false"); return .boolean(false)
        case 110: try literal("null"); return .null
        default: return .number(try numeric())
        }
    }
    mutating func parse() throws -> LLFixtureJSON { let v = try value(); ws(); guard index == b.count else { throw LLFixtureFailure.invalid }; return v }
}
private func llFixtureJSON(_ bytes: [UInt8]) throws -> LLFixtureJSON {
    var parser = try LLFixtureJSONParser(bytes); return try parser.parse()
}
private typealias LLFields = [String: LLFixtureJSON]
private extension Dictionary where Key == String, Value == LLFixtureJSON {
    func field(_ key: String) throws -> LLFixtureJSON { guard let v = self[key] else { throw LLFixtureFailure.invalid }; return v }
}
func llFixtureEntryTicket(_ bytes: [UInt8], challenge: String, previous: String?) throws -> String {
    let m = try llFixtureJSON(bytes).object(["version","server","context","mode","ticket","challenge","previous","expiresInMs"])
    let ticket = try m.field("ticket").text()
    guard try m.field("version").uint(1,1) == 1,
          try m.field("server").text() == "official-community", try m.field("context").text() == "Community", try m.field("mode").text() == "Freeroam",
          try m.field("challenge").text() == challenge, try m.field("expiresInMs").uint(30_000,30_000) == 30_000,
          llFixtureOpaque(challenge), llFixtureOpaque(ticket) else { throw LLFixtureFailure.invalid }
    let actual = try m.field("previous")
    if let p = previous { guard llFixtureOpaque(p), try actual.text() == p else { throw LLFixtureFailure.invalid } }
    else { guard actual.isNull else { throw LLFixtureFailure.invalid } }
    return ticket
}

let llFixtureMaxRevision: UInt64 = 9_007_199_254_740_990
enum LLFixtureOpcode: UInt8 { case properties=1, catalog=2, claimApartment=3, claimGarage=4, releaseApartment=5, releaseGarage=6, routes=7, status=8, profile=9, start=10, abort=11, transferGarage=12
    var propertyMutation: Bool { (3...6).contains(rawValue) || self == .transferGarage }
    var mutation: Bool { propertyMutation || self == .start || self == .abort }
}
struct LLFixtureCommand: Equatable {
    let op: LLFixtureOpcode
    let revision: UInt64?
    let id: String?
    // Transfer's id is the new catalog target, this is the exact old garage token.
    let ownershipID: String?
    init(_ op: LLFixtureOpcode, revision: UInt64? = nil, id: String? = nil, ownershipID: String? = nil) throws {
        if op == .transferGarage {
            guard let r = revision, r <= llFixtureMaxRevision, let i = id, llFixtureID(i,.catalog),
                  let old = ownershipID, llFixtureID(old,.ownership) else { throw LLFixtureFailure.invalid }
        } else if op.propertyMutation {
            guard ownershipID == nil, let r = revision, r <= llFixtureMaxRevision, let i = id,
                  llFixtureID(i, op.rawValue < 5 ? .catalog : .ownership) else { throw LLFixtureFailure.invalid }
        } else if op == .start {
            guard ownershipID == nil, revision == nil, let i = id, llFixtureID(i,.route) else { throw LLFixtureFailure.invalid }
        } else { guard revision == nil, id == nil, ownershipID == nil else { throw LLFixtureFailure.invalid } }
        self.op = op; self.revision = revision; self.id = id; self.ownershipID = ownershipID
    }
    static func parse(_ body: [UInt8]) throws -> LLFixtureCommand {
        guard (1...89).contains(body.count) else { throw LLFixtureFailure.invalid }
        var r = LLFixtureReader(body)
        guard let op = LLFixtureOpcode(rawValue: try r.u8()) else { throw LLFixtureFailure.invalid }
        if op == .transferGarage {
            guard body.count >= 42 else { throw LLFixtureFailure.invalid }
            let revision = try r.u64(), ownershipID = try llFixtureASCII(r.read(32)), id = try llFixtureASCII(r.read(body.count-41))
            return try LLFixtureCommand(op, revision:revision, id:id, ownershipID:ownershipID)
        }
        if op.propertyMutation {
            let revision = try r.u64(), id = try llFixtureASCII(r.read(body.count-9))
            return try LLFixtureCommand(op, revision:revision, id:id)
        }
        if op == .start { return try LLFixtureCommand(op,id:llFixtureASCII(r.read(body.count-1))) }
        guard r.done else { throw LLFixtureFailure.invalid }; return try LLFixtureCommand(op)
    }
    var frame: [UInt8] {
        var body = [op.rawValue]
        if let r = revision { body += llFixtureBE(r,8) }; if let old = ownershipID { body += Array(old.utf8) }; if let i = id { body += Array(i.utf8) }
        return [68] + llFixtureBE(UInt64(body.count),2) + body
    }
}
enum LLFixtureDomainStatus: UInt16 { case ok=200, malformed=400, refused=403, unavailable=404, conflict=409, limited=429, disabled=503 }
struct LLFixtureOwned: Equatable { let id: String; let ownership: String; let capacity: UInt8; let available: Bool? }
// Retain verified row identity internally to check that transfer did not
// replace any entitlements. CID2 still exposes only the bounded count.
struct LLFixtureVehicle: Equatable { let id: String; let modelID: String; let modelAvailable: Bool? }
struct LLFixtureProperties: Equatable {
    let revision: UInt64; let apartment: LLFixtureOwned?; let garage: LLFixtureOwned?
    let vehicles: [LLFixtureVehicle]
    var vehicleCount: UInt8 { UInt8(vehicles.count) }
}
struct LLFixtureCatalogRecord: Equatable { let id: String; let available: Bool; let capacity: UInt8 }
struct LLFixtureCatalog: Equatable { let apartments: [LLFixtureCatalogRecord]; let garages: [LLFixtureCatalogRecord]; let models: [String] }
struct LLFixtureRoute: Equatable { let id: String; let kind: UInt8; let duration: UInt32; let descriptivePoints: UInt32; let count: UInt8 }
enum LLFixtureActivity: Equatable {
    case inactive, active(String,UInt8,UInt8,UInt8,UInt32), ended(UInt8), completed(String,UInt8,UInt32,UInt32)
}
struct LLFixtureProfile: Equatable { let descriptivePoints: UInt32; let completions: UInt16; let bestCount: UInt16 }
enum LLFixtureDomainValue: Equatable { case properties(LLFixtureProperties), catalog(LLFixtureCatalog), routes([LLFixtureRoute]), activity(LLFixtureActivity), profile(LLFixtureProfile) }

private func llDescriptor(_ v: LLFixtureJSON, owned: Bool, garage: Bool, available: Bool, entitlement: Bool = false) throws -> LLFields {
    var required = ["id","label"], optional = [String]()
    if owned { required.append("ownershipId"); optional.append("available") }
    if garage { if owned { optional.append("capacity") } else { required.append("capacity") } }
    if available { required.append("available") }
    if entitlement { optional.append("available") }
    let m = try v.object(required,optional:optional)
    _ = try m.field("id").id(.catalog)
    let label = try m.field("label").text()
    guard (1...256).contains(label.utf8.count) else { throw LLFixtureFailure.invalid }
    if owned { _ = try m.field("ownershipId").id(.ownership) }
    if let value = m["capacity"] { _ = try value.uint(1,16) }
    if let value = m["available"] {
        let flag = try value.bool()
        if entitlement && flag { throw LLFixtureFailure.invalid }
    }
    return m
}
private func llOwned(_ v: LLFixtureJSON, garage: Bool) throws -> LLFixtureOwned? {
    if v.isNull { return nil }
    let m = try llDescriptor(v,owned:true,garage:garage,available:false)
    return try LLFixtureOwned(id:m.field("id").id(.catalog), ownership:m.field("ownershipId").id(.ownership), capacity: UInt8(m["capacity"]?.uint(1,16) ?? 0), available:m["available"]?.bool())
}
private func llProperties(_ v: LLFixtureJSON) throws -> LLFixtureProperties {
    let m = try v.object(["revision","apartment","garage","vehicles","nativeEffects"])
    guard try !m.field("nativeEffects").bool() else { throw LLFixtureFailure.invalid }
    let rows = try m.field("vehicles").values(0,16); var seen = Set<String>(), vehicles = [LLFixtureVehicle]()
    for row in rows {
        let a = try row.object(["vehicleId","model","status"]), id = try a.field("vehicleId").id(.ownership)
        guard try a.field("status").text() == "virtual-entitlement", seen.insert(id).inserted else { throw LLFixtureFailure.invalid }
        let model = try llDescriptor(a.field("model"),owned:false,garage:false,available:false,entitlement:true)
        vehicles.append(try LLFixtureVehicle(id:id,modelID:model.field("id").id(.catalog),modelAvailable:model["available"]?.bool()))
    }
    let apartment = try llOwned(m.field("apartment"),garage:false), garage = try llOwned(m.field("garage"),garage:true)
    if let a = apartment, let g = garage { guard a.ownership != g.ownership else { throw LLFixtureFailure.invalid } }
    return try LLFixtureProperties(revision:m.field("revision").uint(0,llFixtureMaxRevision), apartment:apartment, garage:garage, vehicles:vehicles)
}
private func llCatalogRows(_ value: LLFixtureJSON, garage: Bool) throws -> [LLFixtureCatalogRecord] {
    var seen = Set<String>()
    return try value.values(0,128).map {
        let m = try llDescriptor($0,owned:false,garage:garage,available:true)
        let id = try m.field("id").id(.catalog)
        guard seen.insert(id).inserted else { throw LLFixtureFailure.invalid }
        return try LLFixtureCatalogRecord(id:id,available:m.field("available").bool(),capacity:UInt8(m["capacity"]?.uint(1,16) ?? 0))
    }
}
private func llCatalog(_ v: LLFixtureJSON) throws -> LLFixtureCatalog {
    let m = try v.object(["apartments","garages","vehicleModels"])
    var seen = Set<String>()
    let models = try m.field("vehicleModels").values(0,128).map {
        let d = try llDescriptor($0,owned:false,garage:false,available:false), id = try d.field("id").id(.catalog)
        guard seen.insert(id).inserted else { throw LLFixtureFailure.invalid }; return id
    }
    return try LLFixtureCatalog(apartments:llCatalogRows(m.field("apartments"),garage:false),garages:llCatalogRows(m.field("garages"),garage:true),models:models)
}
private func llKind(_ v: LLFixtureJSON) throws -> UInt8 {
    switch try v.text() { case "Taxi": return 1; case "Cargo": return 2; case "Race": return 3; case "CheckpointSprint": return 4; default: throw LLFixtureFailure.invalid }
}
private func llRoutes(_ v: LLFixtureJSON) throws -> [LLFixtureRoute] {
    var seen = Set<String>()
    return try v.values(0,128).map {
        let m = try $0.object(["id","kind","radiusM","timeLimitMs","points","checkpoints"])
        let id = try m.field("id").id(.route); guard seen.insert(id).inserted else { throw LLFixtureFailure.invalid }
        _ = try m.field("radiusM").uint(4,30)
        let checkpoints = try m.field("checkpoints").values(2,16)
        for cp in checkpoints { for c in try cp.values(3,3) { try c.checkCoordinate() } } // discard all coordinates
        return try LLFixtureRoute(id:id,kind:llKind(m.field("kind")),duration:UInt32(m.field("timeLimitMs").uint(30_000,1_800_000)),descriptivePoints:UInt32(m.field("points").uint(1,100_000)),count:UInt8(checkpoints.count))
    }
}
private func llActivity(_ v: LLFixtureJSON) throws -> LLFixtureActivity {
    let m = try v.object(["active","lastResult"]), active = try m.field("active"), last = try m.field("lastResult")
    if !active.isNull {
        guard last.isNull else { throw LLFixtureFailure.invalid }
        let a = try active.object(["runId","routeId","kind","nextCheckpoint","checkpoints","remainingMs"])
        _ = try a.field("runId").id(.ownership) // validated, not retained
        let count = try a.field("checkpoints").uint(2,16), next = try a.field("nextCheckpoint").uint(0,count-1)
        return try .active(a.field("routeId").id(.route),llKind(a.field("kind")),UInt8(next),UInt8(count),UInt32(a.field("remainingMs").uint(0,1_800_000)))
    }
    if last.isNull { return .inactive }
    if let a = try? last.object(["status"]) {
        let statuses = ["sample-gap","expired","not-credited","unsafe-or-stale","vehicle-or-role-changed","movement-discontinuity","aborted","adapter-invalidated","disconnected"]
        guard let i = try statuses.firstIndex(of:a.field("status").text()) else { throw LLFixtureFailure.invalid }; return .ended(UInt8(i+1))
    }
    let a = try last.object(["status","routeId","kind","points","elapsedMs","runId"])
    guard try a.field("status").text() == "completed" else { throw LLFixtureFailure.invalid }
    _ = try a.field("runId").id(.ownership)
    return try .completed(a.field("routeId").id(.route),llKind(a.field("kind")),UInt32(a.field("points").uint(1,100_000)),UInt32(a.field("elapsedMs").uint(0,1_800_000)))
}
private func llProfile(_ v: LLFixtureJSON) throws -> LLFixtureProfile {
    let m = try v.object(["points","completions","best"]), count = try m.field("completions").uint(0,2048)
    var seen = Set<String>(), sum: UInt64 = 0
    let best = try m.field("best").values(0,Int(count))
    for item in best {
        let a = try item.object(["routeId","bestMs","completions"])
        guard try seen.insert(a.field("routeId").id(.route)).inserted else { throw LLFixtureFailure.invalid }
        _ = try a.field("bestMs").uint(0,1_800_000); sum += try a.field("completions").uint(1,2048)
    }
    guard sum == count else { throw LLFixtureFailure.invalid }
    return try LLFixtureProfile(descriptivePoints:UInt32(m.field("points").uint(0,204_800_000)),completions:UInt16(count),bestCount:UInt16(best.count))
}
func llFixtureDomainValue(_ op: LLFixtureOpcode, _ bytes: [UInt8]) throws -> LLFixtureDomainValue {
    let value = try llFixtureJSON(bytes)
    switch op {
    case .properties,.claimApartment,.claimGarage,.releaseApartment,.releaseGarage,.transferGarage: return .properties(try llProperties(value))
    case .catalog: return .catalog(try llCatalog(value))
    case .routes: return .routes(try llRoutes(value))
    case .status,.start,.abort: return .activity(try llActivity(value))
    case .profile: return .profile(try llProfile(value))
    }
}
private func llEncodedID(_ id: String) -> [UInt8] { [UInt8(id.utf8.count)] + Array(id.utf8) }
private func llDomainPayload(_ value: LLFixtureDomainValue) -> [UInt8] {
    var b = [UInt8]()
    switch value {
    case .properties(let p):
        b += llFixtureBE(p.revision,8)
        for (owned,garage) in [(p.apartment,false),(p.garage,true)] {
            b.append(owned == nil ? 0 : 1); if let o = owned { b += llEncodedID(o.id); b += llEncodedID(o.ownership); if garage { b.append(o.capacity) } }
        }
        b.append(p.vehicleCount)
    case .catalog(let c):
        for (rows,garage) in [(c.apartments,false),(c.garages,true)] {
            b += llFixtureBE(UInt64(rows.count),2)
            for r in rows { b += llEncodedID(r.id); b.append(r.available ? 1:0); if garage { b.append(r.capacity) } }
        }
        b += llFixtureBE(UInt64(c.models.count),2); for id in c.models { b += llEncodedID(id) }
    case .routes(let rows):
        b += llFixtureBE(UInt64(rows.count),2)
        for r in rows { b += llEncodedID(r.id); b.append(r.kind); b += llFixtureBE(UInt64(r.duration),4); b += llFixtureBE(UInt64(r.descriptivePoints),4); b.append(r.count) }
    case .activity(let a):
        switch a {
        case .inactive: b.append(0)
        case .active(let id,let kind,let next,let count,let remaining): b += [1] + llEncodedID(id) + [kind,next,count] + llFixtureBE(UInt64(remaining),4)
        case .ended(let code): b += [2,code]
        case .completed(let id,let kind,let points,let elapsed): b += [2,10] + llEncodedID(id) + [kind] + llFixtureBE(UInt64(points),4) + llFixtureBE(UInt64(elapsed),4)
        }
    case .profile(let p): b += llFixtureBE(UInt64(p.descriptivePoints),4) + llFixtureBE(UInt64(p.completions),2) + llFixtureBE(UInt64(p.bestCount),2)
    }
    return b
}
struct LLFixtureDomainReply {
    let status: LLFixtureDomainStatus
    let value: LLFixtureDomainValue?
    static func parse(_ op: LLFixtureOpcode, header: [UInt8], body: [UInt8]) throws -> LLFixtureDomainReply {
        var r = LLFixtureReader(header)
        guard try r.u8() == 100, let status = LLFixtureDomainStatus(rawValue:try r.u16()) else { throw LLFixtureFailure.invalid }
        let length = try Int(r.u32())
        guard r.done, length == body.count, length <= 262_144 else { throw LLFixtureFailure.invalid }
        if status == .ok { guard length > 0 else { throw LLFixtureFailure.invalid }; return LLFixtureDomainReply(status:status,value:try llFixtureDomainValue(op,body)) }
        guard body.isEmpty else { throw LLFixtureFailure.invalid }; return LLFixtureDomainReply(status:status,value:nil)
    }
    func cid2(_ op: LLFixtureOpcode, peer: LLFixturePeer) throws -> [UInt8] {
        if let v = value {
            switch (op,v) {
            case (.properties,.properties),(.claimApartment,.properties),(.claimGarage,.properties),(.releaseApartment,.properties),(.releaseGarage,.properties),(.transferGarage,.properties),
                 (.catalog,.catalog),(.routes,.routes),(.status,.activity),(.start,.activity),(.abort,.activity),(.profile,.profile): break
            default: throw LLFixtureFailure.invalid
            }
        }
        let body = value.map(llDomainPayload) ?? []
        guard body.count <= 24_576, (status == .ok) == (value != nil), (status == .ok) == (!body.isEmpty) else { throw LLFixtureFailure.invalid }
        return [100,op.rawValue] + llFixtureBE(UInt64(status.rawValue),2) + llFixtureBE(UInt64(body.count),2) + peer.wire + body
    }
}

func llFixtureValidateAccount(_ bytes: [UInt8], expectedID: String) throws {
    let m = try llFixtureJSON(bytes).object(["id","username","preferredMode"])
    let username = try m.field("username").text(), mode = try m.field("preferredMode").text()
    guard llFixtureID(expectedID,.ownership), try m.field("id").id(.ownership) == expectedID,
          (1...128).contains(username.utf8.count), ["Freeroam","Jobs","Racing","Minigames"].contains(mode) else { throw LLFixtureFailure.invalid }
}
