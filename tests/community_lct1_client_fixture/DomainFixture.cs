// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
namespace LibertyLink;

internal sealed partial class Launcher
{
    static T Ok<T>(CommunityTransport.DomainResult<T> result) where T : class
    {
        Check(result.Status == CommunityTransport.DomainStatus.Ok && result.Value != null, "Expected typed success");
        return result.Value!;
    }

    static void Refused<T>(CommunityTransport.DomainResult<T> result, CommunityTransport.DomainStatus expected) where T : class
        => Check(result.Status == expected && result.Value == null, "Expected bounded domain refusal");

    static async Task ExerciseRetiredDomainAsync(string[] args)
    {
        var origin=CommunityOrigin();
        var bearer=Console.ReadLine();
        Check(args.Length==2 && origin?.Host=="127.0.0.1" && bearer?.Length==43,"Disposable retired model fixture");
        var launcher=new Launcher {communityEndpoint=origin,communitySession=bearer};
        await using var transport=launcher.CreateCommunityDomainFixture();
        await transport.JoinFixtureAsync(int.Parse(args[1]));
        var before=Ok(await transport.ReadPropertiesAsync());
        var catalog=Ok(await transport.ReadPropertyCatalogAsync());
        Check(before.Revision==2 && before.Garage?.Id=="garage-a" && before.Vehicles.Count==1 &&
            before.Vehicles[0].Model.Id=="model-a" && before.Vehicles[0].Model.Available==false &&
            catalog.VehicleModels.Count==0 && !before.NativeEffects,"Read durable retired model");
        var moved=Ok(await transport.TransferGarageAsync(2,before.Garage!.OwnershipId,"garage-b"));
        Check(moved.Revision==3 && moved.Garage?.Id=="garage-b" && moved.Garage.OwnershipId!=before.Garage.OwnershipId &&
            moved.Vehicles.SequenceEqual(before.Vehicles) && !moved.NativeEffects,"Preserve retired model on transfer");
        await transport.LeaveAsync();
        Console.WriteLine("PASS real C# retired-model entitlement and transfer");
    }

    static async Task ExerciseDomainAsync(string[] args)
    {
        Check(args.Length >= 7, "Expected actual local TLS fixture and malformed response ports");
        int enabled = int.Parse(args[1]), disabled = int.Parse(args[2]);
        var origin = CommunityOrigin();
        Check(origin is not null && origin.Host == "127.0.0.1", "Fixture HTTPS origin only");
        var la = await Register(origin!, "DomainWinA");
        var lb = await Register(origin!, "DomainWinB");
        var ld = await Register(origin!, "DomainWinDisabled");
        await using var a = la.CreateCommunityDomainFixture();
        await using var b = lb.CreateCommunityDomainFixture();
        await using var off = ld.CreateCommunityDomainFixture();
        await a.JoinFixtureAsync(enabled);
        await b.JoinFixtureAsync(enabled);
        await off.JoinFixtureAsync(disabled);
        Refused(await off.ReadPropertiesAsync(), CommunityTransport.DomainStatus.Unavailable);
        Check(off.State == CommunityTransport.ConnectionState.Connected, "Disabled domain is not a malformed stream");
        await off.LeaveAsync();
        await CommunityRequest(origin!, "logout", ld.communitySession, null);

        await ExpectFailure(() => a.ExchangeFixturePoseAsync(new(1,2,3)), "Domain-only session cannot send P");
        await ExpectFailure(() => a.ClaimPipeFixtureAsync(default), "Domain-only session cannot attach game pipe");
        await ExpectFailure(() => a.ClaimApartmentAsync(0, "unit-a"), "Must read before property mutation");
        var readState = a.ReadPropertiesAsync();
        var readCatalog = a.ReadPropertyCatalogAsync();
        await Task.WhenAll(readState, readCatalog);
        var initial = Ok(await readState);
        Check(initial.Revision == 0 && initial.Apartment == null && initial.Garage == null &&
            initial.Vehicles.Count == 0 && !initial.NativeEffects, "Empty virtual property state");
        var catalog = Ok(await readCatalog);
        Check(catalog.Apartments.Count == 2 && catalog.Garages.Count == 2 &&
            catalog.Garages.All(x => x.Available == true && x.Capacity == 2), "Typed actual catalog");
        try { await a.ClaimApartmentAsync(0,"../unit-a"); throw new Exception("Invalid catalog ID accepted"); }
        catch (ArgumentException) { }
        var apartment = Ok(await a.ClaimApartmentAsync(0, "unit-a"));
        Check(apartment.Revision == 1 && apartment.Apartment?.Id == "unit-a" && !apartment.NativeEffects, "Virtual apartment");
        var other = Ok(await b.ReadPropertiesAsync());
        Check(other.Apartment == null && other.Revision == 0, "Cross-account read separation");
        Refused(await b.ClaimApartmentAsync(0, "unit-a"), CommunityTransport.DomainStatus.Conflict);
        await ExpectFailure(() => b.ReleaseApartmentAsync(0, apartment.Apartment!.OwnershipId), "Refresh after server refusal");
        _ = Ok(await b.ReadPropertiesAsync());
        Refused(await b.ReleaseApartmentAsync(0, apartment.Apartment!.OwnershipId), CommunityTransport.DomainStatus.Denied);
        _ = Ok(await b.ReadPropertiesAsync());
        var otherApartment = Ok(await b.ClaimApartmentAsync(0, "unit-b"));
        Check(otherApartment.Revision == 1 && otherApartment.Apartment?.Id == "unit-b", "Equal account access");
        var garage = Ok(await a.ClaimGarageAsync(1, "garage-a"));
        Check(garage.Revision == 2 && garage.Garage?.Id == "garage-a" && garage.Garage.Capacity == 2, "Virtual garage");
        Refused(await b.ReleaseGarageAsync(1, garage.Garage!.OwnershipId), CommunityTransport.DomainStatus.Denied);
        await ExpectFailure(() => a.ReleaseGarageAsync(1, garage.Garage!.OwnershipId), "Stale local revision");
        await a.ReconnectFixtureAsync();
        await ExpectFailure(() => a.ReleaseGarageAsync(2, garage.Garage!.OwnershipId), "Read required after explicit reconnect");
        var restored = Ok(await a.ReadPropertiesAsync());
        Check(restored.Revision == 2 && restored.Garage?.OwnershipId == garage.Garage!.OwnershipId &&
            restored.Apartment?.OwnershipId == apartment.Apartment!.OwnershipId, "Same account owns the same virtual records after reconnect");
        await ExpectFailure(() => a.TransferGarageAsync(2,garage.Garage.OwnershipId,"garage-b"), "Refresh catalog after reconnect before transfer");
        _ = Ok(await a.ReadPropertyCatalogAsync());
        await ExpectFailure(() => a.TransferGarageAsync(2,new string('f',32),"garage-b"), "Old garage token must match");
        await ExpectFailure(() => a.TransferGarageAsync(2,garage.Garage.OwnershipId,"garage-a"), "Cannot transfer to current garage");
        try { await a.TransferGarageAsync(2,garage.Garage.OwnershipId,"../garage"); throw new Exception("Malformed transfer accepted"); }
        catch (ArgumentException) { }
        var moved = Ok(await a.TransferGarageAsync(2,garage.Garage.OwnershipId,"garage-b"));
        Check(moved.Revision==3 && moved.Garage?.Id=="garage-b" && moved.Garage.OwnershipId!=garage.Garage.OwnershipId &&
            moved.Apartment==garage.Apartment && moved.Vehicles.SequenceEqual(garage.Vehicles) && !moved.NativeEffects, "Exact virtual garage transfer");
        await ExpectFailure(() => a.TransferGarageAsync(2,garage.Garage.OwnershipId,"garage-a"), "No stale transfer retry");
        var releasedGarage = Ok(await a.ReleaseGarageAsync(3, moved.Garage!.OwnershipId));
        Check(releasedGarage.Revision == 4 && releasedGarage.Garage == null, "Garage release");
        var released = Ok(await a.ReleaseApartmentAsync(4, apartment.Apartment!.OwnershipId));
        Check(released.Revision == 5 && released.Apartment == null, "Apartment release");

        await ExpectFailure(() => a.StartActivityAsync("test-taxi"), "Read activity status before mutation");
        var routes = Ok(await a.ListActivitiesAsync()).Routes;
        Check(routes.Count == 1 && routes[0].Id == "test-taxi" &&
            routes[0].Kind == CommunityTransport.ActivityKind.Taxi && routes[0].Checkpoints.Count == 2,
            "Actual typed activity catalog");
        var status = Ok(await a.ReadActivityStatusAsync());
        Check(status.Active == null && status.LastResult == null, "No active activity");
        Refused(await a.StartActivityAsync("test-taxi"), CommunityTransport.DomainStatus.Conflict);
        await ExpectFailure(() => a.AbortActivityAsync(), "Refresh activity after rejected start");
        _ = Ok(await a.ReadActivityStatusAsync());
        _ = Ok(await a.AbortActivityAsync());
        var profile = Ok(await a.ReadActivityProfileAsync());
        Check(profile.Points == 0 && profile.Completions == 0 && profile.Best.Count == 0, "No client reward");

        await CommunityRequest(origin!, "logout", la.communitySession, null);
        await ExpectFailure(() => a.ReadPropertiesAsync(), "Issuer revocation denies existing seat");
        Check(a.State == CommunityTransport.ConnectionState.Interrupted, "Revoked stream closes");
        await ExpectFailure(() => a.ReconnectFixtureAsync(), "Revoked binding cannot reconnect");
        await b.LeaveAsync();
        await CommunityRequest(origin!, "logout", lb.communitySession, null);

        await ExerciseSharedGeneration(origin!, enabled);

        // These validate strict client framing and schema independently of the
        // real server's own schema projection. Nothing can become a native effect.
        await using (var uncertain = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()),
            generationWire:true, domainOnly:true))
        {
            await uncertain.JoinFixtureAsync(int.Parse(args[3]));
            var initialGarage = Ok(await uncertain.ReadPropertiesAsync());
            _ = Ok(await uncertain.ReadPropertyCatalogAsync());
            await ExpectFailure(() => uncertain.TransferGarageAsync(1,initialGarage.Garage!.OwnershipId,"garage-b"), "Transfer may commit before transport loss");
            Check(uncertain.State == CommunityTransport.ConnectionState.Interrupted, "Lost mutation reply closes socket");
            await uncertain.ReconnectFixtureAsync();
            await ExpectFailure(() => uncertain.TransferGarageAsync(1,initialGarage.Garage!.OwnershipId,"garage-b"), "No retry on old revision");
            var known = Ok(await uncertain.ReadPropertiesAsync());
            Check(known.Revision == 2 && known.Garage?.Id == "garage-b" &&
                known.Garage.OwnershipId!=initialGarage.Garage!.OwnershipId &&
                known.Vehicles.SequenceEqual(initialGarage.Vehicles), "Refresh detects one already committed garage transfer");
            _ = Ok(await uncertain.ReadPropertyCatalogAsync());
            var cleared = Ok(await uncertain.TransferGarageAsync(2,known.Garage!.OwnershipId,"garage-a"));
            Check(cleared.Revision == 3 && cleared.Garage?.Id == "garage-a" &&
                cleared.Vehicles.SequenceEqual(known.Vehicles), "Explicit next transfer after refresh");
        }
        foreach (var target in args.Skip(4).Take(2).Select(int.Parse))
        {
            await using var fakeTransfer = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()),
                generationWire:true, domainOnly:true);
            await fakeTransfer.JoinFixtureAsync(target);
            var prior = Ok(await fakeTransfer.ReadPropertiesAsync());
            _ = Ok(await fakeTransfer.ReadPropertyCatalogAsync());
            await ExpectFailure(() => fakeTransfer.TransferGarageAsync(1,prior.Garage!.OwnershipId,"garage-b"),
                "Changed entitlement or unavailable transfer receipt is uncertain");
            Check(fakeTransfer.State == CommunityTransport.ConnectionState.Interrupted, "Bad transfer receipt closes transport");
        }
        foreach (var target in args.Skip(6).Select(int.Parse))
        {
            await using var fake = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()),
                generationWire:true, domainOnly:true);
            await fake.JoinFixtureAsync(target);
            await ExpectFailure(() => fake.ReadPropertiesAsync(), "Reject malformed or unauthorized domain response");
            Check(fake.State == CommunityTransport.ConnectionState.Interrupted, "Bad D response closes transport");
        }
        try
        {
            _ = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()),domainOnly:true);
            throw new Exception("Legacy domain-only constructor accepted");
        }
        catch (ArgumentException) { }
        await using var legacy = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()));
        await ExpectFailure(() => legacy.ReadPropertiesAsync(), "Legacy client cannot issue D");
        Check(legacy.State == CommunityTransport.ConnectionState.New, "Legacy no wire side effects");
        Console.WriteLine("WINDOWS DOMAIN CLIENT PASSED: actual TLS/HTTPS, typed virtual ownership/transfer, rate, reconnect/revoke/disabled, strict malformed response rejection; no gameplay");
    }

    static async Task ExerciseSharedGeneration(Uri origin, int port)
    {
        var launcher = await Register(origin, "SharedWindows");
        var other = await Register(origin, "PeerWindows");
        await using var shared = launcher.CreateCommunitySharedFixture();
        await using var peer = other.CreateCommunityTransportFixture(generationWire: true);
        await shared.JoinFixtureAsync(port);
        await peer.JoinFixtureAsync(port);
        await ExpectFailure(() => peer.ReadPropertiesAsync(), "Ordinary generation still refuses D");
        await ExpectFailure(() => shared.ReadPropertiesAsync(), "No D before pipe claim");
        var key = await shared.ClaimPipeFixtureAsync(default);
        Check(key.Valid, "Generation required");
        await ExpectFailure(() => shared.ReadPropertiesAsync(), "No D before first T");
        await ExpectFailure(() => shared.ExchangeFixturePoseAsync(new(1,2,3)), "No anonymous P");
        await ExpectFailure(() => shared.ExchangeFixturePoseAsync(new(1,2,3), expected: default(CommunityTransport.PeerKey)),
            "No foreign-generation P");
        await ExpectFailure(() => shared.ReconnectFixtureAsync(), "Cannot replace a claimed generation");
        // Feed the real native pipe payload handler and parse its exact CIP2 response.
        var payload = Convert.FromHexString("3f8000004000000040400000");
        Task<byte[]> Tick() => CommunityNativePipe.ExchangePositionAsync(shared, key, payload, default);
        await ExpectFailure(() => CommunityNativePipe.ExchangePositionAsync(shared, key, payload[..11], default),
            "Truncated pipe position");
        Check((await Tick()).SequenceEqual(new byte[] { (byte)'T', 0 }), "Initial empty CIP2 response");
        var seen = await peer.ExchangeFixturePoseAsync(new(3,2,1));
        Check(seen.Count == 1 && seen[0].Key == key && seen[0].Sequence == 1, "Peer sees exact generation");
        var state = Ok(await shared.ReadPropertiesAsync());
        var pending = shared.ClaimApartmentAsync(state.Revision, "unit-a");
        await ExpectFailure(() => shared.ListActivitiesAsync(), "Bound shared D backlog");
        var samples = await Tick();
        Check(samples.Length == 42 && samples[0] == 'T' && samples[1] == 1 &&
            new Guid(samples.AsSpan(2,16)) == key.Epoch &&
            BinaryPrimitives.ReadUInt64BigEndian(samples.AsSpan(18,8)) != key.Generation &&
            BinaryPrimitives.ReadUInt32BigEndian(samples.AsSpan(26,4)) == 1 &&
            samples.AsSpan(30).SequenceEqual(Convert.FromHexString("40400000400000003f800000")),
            "CIP2 peer row alongside pending D");
        var apartment = Ok(await pending);
        Check(apartment.Apartment?.Id == "unit-a" && !apartment.NativeEffects, "Shared virtual apartment");
        await Tick();
        var garage = Ok(await shared.ClaimGarageAsync(apartment.Revision, "garage-a"));
        Check(garage.Garage?.Id == "garage-a" && garage.Revision == 2 && !garage.NativeEffects, "Shared virtual garage");
        await Tick();
        Check(Ok(await shared.ListActivitiesAsync()).Routes.Single().Id == "test-taxi", "Shared taxi catalog");
        await Tick();
        _ = Ok(await shared.ReadActivityStatusAsync());
        await Tick();
        Refused(await shared.StartActivityAsync("test-taxi"), CommunityTransport.DomainStatus.Conflict);
        await Tick();
        seen = await peer.ExchangeFixturePoseAsync(new(3,2,1));
        Check(seen.Single().Key == key && seen.Single().Sequence == 7, "D preserves P/T generation and sequence");
        await Task.Delay(800);
        await ExpectFailure(() => shared.ReadPropertiesAsync(), "Stale T cannot authorize D");
        await Tick();
        Check(Ok(await shared.ReadActivityProfileAsync()).Points == 0, "Untrusted P never earns rewards");
        await CommunityRequest(origin, "logout", launcher.communitySession, null);
        await ExpectFailure(() => shared.ReadPropertiesAsync(), "Revocation closes shared D");
        Check(shared.State == CommunityTransport.ConnectionState.Interrupted, "Lost shared grant");
        await ExpectFailure(() => Tick(), "Revocation also stops P");
        await peer.LeaveAsync();
        await CommunityRequest(origin, "logout", other.communitySession, null);
        Console.WriteLine("SHARED GENERATION PASSED: real P/T + D/d, two accounts, pipe claim, virtual properties, no untrusted job or reward");
    }
}
