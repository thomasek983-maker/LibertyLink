// SPDX-License-Identifier: GPL-3.0-only
// No game executable or native/OS profile identity is exercised here. This is
// the real managed account-ticket callback and transport in a disposable room.
using System.Globalization;

namespace LibertyLink;

internal sealed partial class Launcher
{
    private static void Output(string line){Console.WriteLine(line);Console.Out.Flush();}
    private static string Key(CommunityTransport.PeerKey key)
    {
        if(!key.Valid)throw new InvalidDataException("Invalid fixture key");
        return Convert.ToHexString(key.Epoch.ToByteArray()).ToLowerInvariant()+" "+key.Generation;
    }
    private static string Position(CommunityTransport.Pose p)=>
        FormattableString.Invariant($"{p.X:R} {p.Y:R} {p.Z:R}");
    private static void Property(CommunityTransport.DomainResult<CommunityTransport.PropertyState> r)
    {
        if(r.Value is { } v)
        {
            if(v.NativeEffects)throw new InvalidDataException("Unexpected domain effect");
            Output($"PROPERTIES {(int)r.Status} {v.Revision} {v.Apartment?.Id??"-"} {v.Garage?.Id??"-"} {v.Vehicles.Count}");
        }
        else Output($"PROPERTIES {(int)r.Status}");
    }
    private static void Activity(CommunityTransport.DomainResult<CommunityTransport.ActivityStatus> r)=>
        Output($"ACTIVITY {(int)r.Status} {(r.Value?.Active==null?0:1)}");
    internal static async Task Main(string[] args)
    {
        try
        {
            CultureInfo.CurrentCulture=CultureInfo.InvariantCulture;
            if(args.Length!=1||!int.TryParse(args[0],out int port)||port is <1024 or >65535||
               CommunityOrigin() is not { } origin||origin.Host!="127.0.0.1")throw new InvalidOperationException();
            string? token=Console.ReadLine();
            if(token is not {Length:43}||!token.All(c=>char.IsAsciiLetterOrDigit(c)||c is '-' or '_'))throw new InvalidOperationException();
            var launcher=new Launcher{communityEndpoint=origin,communitySession=token};
            using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(100));
            var ct=timeout.Token;
            await using var transport=launcher.CreateCommunitySharedFixture();
            await transport.JoinFixtureAsync(port,ct);
            // Claim the admission exactly as the existing shared fixture. There
            // is no actual OS pipe, and reconnect stays forbidden while pinned.
            var key=await transport.ClaimPipeFixtureAsync(ct);
            Output("READY "+Key(key));
            for(int i=0;i<150;i++)
            {
                var line=await Console.In.ReadLineAsync(ct);
                if(line==null||line.Length>128)throw new InvalidOperationException();
                var p=line.Split(' ',StringSplitOptions.RemoveEmptyEntries);
                switch(p.ElementAtOrDefault(0))
                {
                    case "POSE" when p.Length==4:
                        var pose=new CommunityTransport.Pose(float.Parse(p[1]),float.Parse(p[2]),float.Parse(p[3]));
                        var samples=await transport.ExchangeFixturePoseAsync(pose,ct,key);
                        Output("SAMPLES "+samples.Count+(samples.Count==0?"":" "+string.Join(" ",samples.Select(x=>Key(x.Key)+" "+x.Sequence+" "+Position(x.Position)))));
                        break;
                    case "PROPERTIES" when p.Length==1:
                        Property(await transport.ReadPropertiesAsync(ct));break;
                    case "CATALOG" when p.Length==1:
                        var catalog=await transport.ReadPropertyCatalogAsync(ct);
                        Output($"CATALOG {(int)catalog.Status} {catalog.Value?.Apartments.Count??0} {catalog.Value?.Garages.Count??0}");break;
                    case "CLAIM" when p.Length==3:
                        Property(await transport.ClaimApartmentAsync(ulong.Parse(p[1]),p[2],ct));break;
                    case "ROUTES" when p.Length==1:
                        var routes=await transport.ListActivitiesAsync(ct);
                        Output($"ROUTES {(int)routes.Status} {routes.Value?.Routes.Count??0}");break;
                    case "ACTIVITY" when p.Length==1:
                        Activity(await transport.ReadActivityStatusAsync(ct));break;
                    case "START" when p.Length==2:
                        Activity(await transport.StartActivityAsync(p[1],ct));break;
                    case "PROFILE" when p.Length==1:
                        var profile=await transport.ReadActivityProfileAsync(ct);
                        Output($"PROFILE {(int)profile.Status} {profile.Value?.Points??0} {profile.Value?.Completions??0}");break;
                    case "QUIT" when p.Length==1:
                        await transport.LeaveAsync();Output("QUIT");return;
                    default:throw new InvalidOperationException();
                }
            }
            throw new InvalidOperationException();
        }
        catch(Exception e)
        {
            // Only a type label, never request data or bearer.
            Console.Error.WriteLine("Managed cross-runtime fixture refused: "+e.GetType().Name);Environment.ExitCode=2;
        }
    }
}
