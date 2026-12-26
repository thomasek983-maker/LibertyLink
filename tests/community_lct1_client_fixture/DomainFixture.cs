// SPDX-License-Identifier: GPL-3.0-only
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

    static async Task ExerciseDomainAsync(string[] args)
    {
        Check(args.Length >= 5, "Expected actual local TLS fixture and malformed response ports");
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
        var releasedGarage = Ok(await a.ReleaseGarageAsync(2, garage.Garage.OwnershipId));
        Check(releasedGarage.Revision == 3 && releasedGarage.Garage == null, "Garage release");
        var released = Ok(await a.ReleaseApartmentAsync(3, apartment.Apartment!.OwnershipId));
        Check(released.Revision == 4 && released.Apartment == null, "Apartment release");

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

        // These validate strict client framing and schema independently of the
        // real server's own schema projection. Nothing can become a native effect.
        await using (var uncertain = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()),
            generationWire:true, domainOnly:true))
        {
            await uncertain.JoinFixtureAsync(int.Parse(args[3]));
            _ = Ok(await uncertain.ReadPropertiesAsync());
            await ExpectFailure(() => uncertain.ClaimApartmentAsync(0,"unit-a"), "Mutation may commit before transport loss");
            Check(uncertain.State == CommunityTransport.ConnectionState.Interrupted, "Lost mutation reply closes socket");
            await uncertain.ReconnectFixtureAsync();
            await ExpectFailure(() => uncertain.ClaimApartmentAsync(0,"unit-a"), "No retry on old revision");
            var known = Ok(await uncertain.ReadPropertiesAsync());
            Check(known.Revision == 1 && known.Apartment?.Id == "unit-a", "Refresh detects already committed virtual ownership");
            var cleared = Ok(await uncertain.ReleaseApartmentAsync(1,known.Apartment!.OwnershipId));
            Check(cleared.Revision == 2 && cleared.Apartment == null, "Explicit next mutation after refresh");
        }
        foreach (var target in args.Skip(4).Select(int.Parse))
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
        Console.WriteLine("WINDOWS DOMAIN CLIENT PASSED: actual TLS/HTTPS, typed virtual ownership, rate, reconnect/revoke/disabled, strict malformed response rejection; no gameplay");
    }
}
