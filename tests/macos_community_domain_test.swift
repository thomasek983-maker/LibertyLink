import Foundation
private func check(_ p:Bool){if !p{fatalError("domain fixture assertion")}}
private func mock(_ challenge:String,_ previous:String?) async throws->String{var b=Data(base64Encoded:challenge.replacingOccurrences(of:"-",with:"+").replacingOccurrences(of:"_",with:"/")+"=")!;b[0]=1;return b.base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"")}
private func props(_ r:DomainResult)->DomainProperties{guard case let .properties(p)?=r.value,r.status == .ok else{fatalError("property result")};return p}
private func activity(_ r:DomainResult)->DomainActivityStatus{guard case let .activityStatus(a)?=r.value,r.status == .ok else{fatalError("activity result")};return a}
@main struct Fixture {
    static func main()async throws{
        let args=CommandLine.arguments,anchor=try Data(contentsOf:URL(fileURLWithPath:args[1])),port=UInt16(args[2])!,scenario=args[3]
        let a=try CommunityLCT1Test(port:port,testAnchorDER:anchor,mode:.domain,entry:mock)
        do{_=try await a.admitGeneration();fatalError("domain cannot expose visual admission")}catch let e as LCT1Failure{check(e == .invalidState)}
        try await a.admitDomain();check(await a.generationAdmission()==nil);check(await a.generationSnapshot().isEmpty)
        do{_=try await a.sampleGeneration(x:1,y:2,z:3);fatalError("domain P allowed")}catch let e as LCT1Failure{check(e == .invalidState)}
        do{_=try await a.domain(.claimApartment(0,"x"));fatalError("mutation without read")}catch let e as DomainFailure{check(e == .refreshRequired)}
        do{_=try await a.domain(.startActivity("route"));fatalError("activity mutation without read")}catch let e as DomainFailure{check(e == .refreshRequired)}
        do{_=try await a.domain(.claimApartment(0,"BAD"));fatalError("bad ID")}catch let e as DomainFailure{check(e == .invalidRequest)}
        if scenario=="concurrent"{
            let first=Task{try await a.domain(.readProperties)}
            // Fake server deliberately withholds read response for 350 ms.
            try await Task.sleep(nanoseconds:60_000_000)
            do{_=try await a.domain(.catalog);fatalError("interleaved D accepted")}catch let e as LCT1Failure{check(e == .invalidState)}
            check(props(try await first.value).revision==1);try await a.quit();print("concurrent D rejected while first pending");return
        }
        if scenario.hasPrefix("bad-"){
            do{_=try await a.domain(.readProperties);fatalError("malformed domain response")}catch let e as DomainFailure{check(e == .malformed)}
            do{try await a.admitDomain(reconnect:true);fatalError("malformed read reconnect")}catch let e as LCT1Failure{check(e == .invalidState)}
            print("\(scenario) rejected");return
        }
        if scenario=="lost" || scenario=="wrong-revision"{
            check(props(try await a.domain(.readProperties)).revision==1)
            do{_=try await a.domain(.claimApartment(1,"apt"));fatalError("ambiguous mutation accepted")}catch let e as DomainFailure{check(e == .uncertainMutation)}
            do{_=try await a.domain(.claimApartment(1,"apt"));fatalError("automatic retry")}catch let e as LCT1Failure{check(e == .invalidState)}
            try await a.admitDomain(reconnect:true)
            do{_=try await a.domain(.claimApartment(1,"apt"));fatalError("stale revision retry")}catch let e as DomainFailure{check(e == .refreshRequired)}
            check(props(try await a.domain(.readProperties)).revision==2)
            try await a.quit();print("\(scenario): uncertain mutation, explicit reconnect, refresh only; no replay");return
        }
        check(props(try await a.domain(.readProperties)).revision==1)
        let apartment=props(try await a.domain(.claimApartment(1,"apt")));check(apartment.revision==2&&apartment.apartment?.id=="apt")
        guard case let .catalog(catalog)?=(try await a.domain(.catalog)).value else{fatalError("catalog")};check(catalog.apartments.count==1&&catalog.garages.count==1)
        let garage=props(try await a.domain(.claimGarage(2,"garage")));check(garage.revision==3&&garage.garage?.capacity==2)
        let released=props(try await a.domain(.releaseApartment(3,apartment.apartment!.ownershipID)));check(released.revision==4&&released.apartment==nil)
        let releasedGarage=props(try await a.domain(.releaseGarage(4,garage.garage!.ownershipID)));check(releasedGarage.revision==5&&releasedGarage.garage==nil)
        guard case let .routes(routes)?=(try await a.domain(.listActivities)).value else{fatalError("routes")};check(routes.count==1&&routes[0].kind == .taxi)
        check(activity(try await a.domain(.activityStatus)).active==nil)
        check(activity(try await a.domain(.startActivity("route"))).active?.routeID=="route")
        guard case let .activityProfile(profile)?=(try await a.domain(.activityProfile)).value else{fatalError("profile")};check(profile.points==0)
        check(activity(try await a.domain(.abortActivity)).active==nil)
        let denied=try await a.domain(.readProperties);check(denied.status == .denied&&denied.value==nil)
        do{_=try await a.domain(.claimApartment(5,"apt"));fatalError("failed read revision retained")}catch let e as DomainFailure{check(e == .refreshRequired)}
        try await a.quit();print("all 11 typed domain requests, revision refresh, activity status, denial and no P/IPC PASS")
    }
}
